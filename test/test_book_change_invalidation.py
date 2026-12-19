"""Run with python3 test/test_book_change_invalidation.py."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# A book written in place keeps its old cover and position on the card, and in
# Home's recents cache, unless its cache is cleared along with the Library index.
missing = []
for path in sorted((ROOT / "src").rglob("*.cpp")):
    if path.name == "main.cpp":  # the idle index build marks its own retry
        continue
    lines = path.read_text().splitlines()
    for i, line in enumerate(lines):
        window = lines[max(0, i - 3) : i + 1]
        if "markLibraryIndexDirty()" in line and not any("clearBookCache(" in w for w in window):
            missing.append(f"{path.relative_to(ROOT)}:{i + 1}")
assert not missing, "Library index dirtied without clearBookCache: " + ", ".join(missing)
print("ok")
