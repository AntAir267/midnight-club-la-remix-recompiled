Writes game/citylight.bin from the player's own copies of Remix, MC3 and MC2 (see DESIGN.md, "City lighting"). Run in this folder, in order:
ex.py MC3_GAME_DIR (packs into x/), m2b.py MC2_DIR (MC2 models into x/mc2), mapb.py tokyo, la_map.py, gen.py tokyo, gen.py la, pack.py. Needs numpy. x/ stays out of the repo.
