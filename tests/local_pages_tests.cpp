#include "local_pages.hpp"
#include "new_project.hpp"

#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

using namespace stellar;
namespace fs = std::filesystem;
namespace {

void expect(bool condition, const std::string& message) { if (!condition) throw std::runtime_error(message); }
void same(const std::string& got, const std::string& wanted) { expect(got == wanted, "got \"" + got + "\", wanted \"" + wanted + "\""); }

void addresses() {
    const auto found = local_addresses("La aplicación está en **http://localhost:8000** y `http://127.0.0.1:3000/cart?a=1`. Also localhost:5173, http://localhost:8000/again, "
                                       "postgres://localhost:5999/db, localhost:5432 and me@localhost:2222.");
    expect(found.size() == 3, "three addresses");
    same(found[0], "http://localhost:8000/");
    same(found[1], "http://localhost:3000/cart?a=1");
    same(found[2], "http://localhost:5173/");
    same(local_addresses("Open http://localhost:4321/blog.")[0], "http://localhost:4321/blog");
    expect(local_addresses("[here](http://localhost:8080/) and nothing at example.com:8000").size() == 1, "only this computer's");
    expect(local_port("http://localhost:8000/cart") == 8000 && local_port("http://[::1]:99") == 99 && local_port("https://localhost/") == 443, "ports");
    expect(local_port("https://example.com:8000/") == 0 && local_port("http://localhost.example.com:80/") == 0 && local_port("file:///tmp/a") == 0, "not of this computer");
    const auto root = fs::temp_directory_path() / ("stellar-local-pages-" + std::to_string(::getpid()));
    fs::create_directories(root / "docs");
    std::ofstream(root / "docs/my plan.html") << "<title>Plan</title>";
    same(browse_address("8000", root), "http://localhost:8000/");
    same(browse_address(" :8000 ", root), "http://localhost:8000/");
    same(browse_address("localhost:3000/cart", root), "http://localhost:3000/cart");
    same(browse_address("nodejs.org", root), "https://nodejs.org/");
    same(browse_address("nodejs.org/api?x=1", root), "https://nodejs.org/api?x=1");
    same(browse_address("192.168.1.4:80", root), "http://192.168.1.4:80/");
    same(browse_address("HTTPS://Example.com/A", root), "https://Example.com/A");
    const auto page = browse_address("docs/my plan.html", root);
    expect(page.rfind("file:///", 0) == 0 && page.find("my%20plan.html") != std::string::npos, "a page of the project");
    same(address_words(page, root), "docs/my plan.html");
    same(browse_address(page, root), page);
    for (const char* bad : {"", "how does it work", "/etc/passwd", "file:///etc/passwd", "../../etc/passwd", "javascript:alert(1)", "data:text/html,x", "ftp://a.com", "chrome://settings", "99999", "word"}) same(browse_address(bad, root), "");
    same(address_words("http://localhost:8000/", root), "localhost:8000");
    same(address_words("https://www.nodejs.org/api/", root), "nodejs.org/api/");
    fs::remove_all(root);
}

void commands() {
    const fs::path root = "/work/shop";
    const auto check = [&](const char* line, const char* command, const char* folder = "/work/shop") {
        const auto found = serve_command(line, 8000, root);
        same(found.command, command);
        if (*command) same(found.folder.string(), folder);
    };
    check("python3 -m http.server 8000", "python3 -m http.server 8000");
    check("cd web && nohup npx serve -l 8000 > /tmp/log 2>&1 &", "npx serve -l 8000", "/work/shop/web");
    check("setsid -f python3 -m http.server 8000 </dev/null &>/dev/null & sleep 1; curl -sI http://localhost:8000", "python3 -m http.server 8000");
    check("PORT=8000 npm run dev &", "PORT=8000 npm run dev");
    check("cd \"/srv/my app\" && node server.js --port=8000 >>log 2>&1 & disown", "node server.js --port=8000", "/srv/my app");
    check("curl http://localhost:8000", "");
    check("lsof -i :8000 | grep LISTEN", "");
    check("python3 -m http.server 18000", "");
    check("node $SERVER 8000", "");
    check("cat > a.sh <<'EOF'\nserve 8000\nEOF", "");
}

void problems() {
    same(page_problem("missing", "http://localhost:8000/img/cuenco%20azul.png?v=2", ""), "cuenco azul.png was not found");
    same(page_problem("status", "http://localhost:8000/api/cart", "500"), "cart answered 500");
    same(page_problem("status", "http://localhost:8000/api/cart", "404"), "cart was not found");
    same(page_problem("error", "Uncaught total is not defined", "http://localhost:8000/cart.js:42"), "cart.js:42 · total is not defined");
    same(page_problem("console", "Something broke", ""), "Something broke");
}

// A real server: seen, read, and gone.
void server() {
    const auto root = fs::canonical(fs::temp_directory_path()) / ("stellar-served-" + std::to_string(::getpid()));
    fs::create_directories(root);
    std::ofstream(root / "index.html") << "<!doctype html><html><head><title> Tienda &amp; taller\n </title></head></html>";
    const int port = 20000 + ::getpid() % 20000;
    expect(!port_answers(port), "nothing there yet");
    BackgroundCommand command;
    std::string error;
    const auto line = "python3 -m http.server " + std::to_string(port);
    expect(command.start(root, line, error), error);
    for (int i = 0; i < 100 && !port_answers(port); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (!port_answers(port)) { std::cout << "no python3: the server was not tested\n"; fs::remove_all(root); return; }
    const auto look = look_at_port(port);
    expect(look.page, "it speaks HTTP");
    same(look.title, "Tienda & taller");
    bool seen = false;
    for (const auto& one : local_listeners()) if (one.port == port) {
        seen = true;
        expect(one.command.find("http.server " + std::to_string(port)) != std::string::npos, "its command: " + one.command);
        same(one.folder.string(), root.string());
    }
    expect(seen, "it is among those that listen");
    command.stop();
    expect(!port_answers(port), "gone");
    fs::remove_all(root);
}

} // namespace

int main() {
    try {
        addresses();
        commands();
        problems();
        server();
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
    std::cout << "ok\n";
    return 0;
}
