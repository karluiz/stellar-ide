# Packs the automatons' portraits for the app: for each one a still (160 px) and two sheets of frames
# (9 x 9 cells of 128 px): calm, the loop it keeps at rest, and talk, where it turns to face you.
#   pack.py CLIPS_DIR OUT_DIR      CLIPS_DIR holds z2/NN-look.mp4, z2/NN-talk.mp4, z3/... (see CAST)
import sys, numpy as np, imageio.v3 as iio
from PIL import Image
CELL, GRID = 128, 9
# name, folder, number, the clip it rests with, the frames of that clip that are kept, the frames of the talk that
# are kept (the ones left out have a shift of the framing, or letters the model wrote into the picture)
CAST = [("steel", "z2", 0, "look", (0, 73), (0, 73)), ("ribbon", "z2", 1, "look", (22, 73), (0, 73)), ("clockwork", "z2", 2, "look", (0, 73), (0, 73)),
        ("sentinel", "z2", 3, "look", (0, 73), (0, 73)), ("lacquer", "z2", 4, "look", (0, 73), (0, 73)), ("antenna", "z2", 5, "look", (32, 73), (0, 73)),
        ("flowers", "z3", 1, "look", (35, 73), (0, 73)), ("iron", "z3", 2, "look", (31, 73), (0, 73)),
        ("porcelain", "z8", 0, "look", (0, 73), (0, 73)), ("helmet", "z8", 1, "look", (0, 73), (0, 73)), ("brassmind", "z8", 2, "look", (0, 73), (0, 73)),
        ("nightglass", "z8", 3, "look", (0, 73), (0, 73)), ("slate", "z8", 4, "look", (0, 73), (0, 73)), ("onyx", "z8", 5, "look", (0, 22), (0, 36)),
        ("ember", "z8", 6, "look", (0, 73), (0, 73)), ("signal", "z8", 7, "look", (0, 73), (0, 73)),
        ("enamel", "z10", 0, "idle", (0, 73), (0, 73)), ("crimson", "z10", 1, "idle", (0, 73), (0, 73)), ("aqua", "z10", 2, "idle", (0, 73), (7, 73)),
        ("frost", "z10", 3, "idle", (0, 29), (0, 73))]
src, out = sys.argv[1], sys.argv[2]
def sheet(frames, path):
    page = Image.new("RGB", (CELL * GRID, CELL * GRID))
    for i, frame in enumerate(frames[:GRID * GRID]):
        page.paste(Image.fromarray(frame).resize((CELL, CELL), Image.LANCZOS), ((i % GRID) * CELL, (i // GRID) * CELL))
    page.save(path, quality=84)
for name, folder, number, rest, (first, last), (begins, ends) in CAST:
    talk = iio.imread(f"{src}/{folder}/{number:02d}-talk.mp4")[begins:ends]; calm = iio.imread(f"{src}/{folder}/{number:02d}-{rest}.mp4")[first:last]
    Image.fromarray(talk[0]).resize((160, 160), Image.LANCZOS).save(f"{out}/{name}.jpg", quality=88)
    sheet(calm, f"{out}/{name}-calm.jpg"); sheet(talk, f"{out}/{name}-talk.jpg")
    print(name, "calm", len(calm), "talk", len(talk))
