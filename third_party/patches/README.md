# Toolkit patches waiting for upstream

Changes to Raven (`third_party/Raven`, from karluiz/raven-engine) that Stellar's design needs but that
could not be landed in Raven's repository from here. Apply one with:

    git -C third_party/Raven apply ../patches/<name>.patch

- `raven-bold-selected-tab.patch` — draws the selected tab's title in the bold face of the tab view's
  font (its own, or the theme's) in every tab style, so the current tab reads by weight as well as by
  its mark. Unselected titles keep the regular face.
