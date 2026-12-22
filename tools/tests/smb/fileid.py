# v1.50 (issue #21): every file keeps its ID while others come and go - the
# Finder tells files apart by it. Before, the ID was the place in the listing.
import smbclient
smbclient.register_session("10.77.0.2", username="user", password="amiga")
D = r"\\10.77.0.2\amiga\adf\ids"
try: smbclient.mkdir(D)
except Exception: pass
def ids():
    return {e.name: e.inode() for e in smbclient.scandir(D)}
for i in range(0, 40, 2):
    with smbclient.open_file(D + "\\f%02d.txt" % i, "w") as f: f.write("x")
a = ids()
for i in range(1, 40, 2):                     # new files between the old ones
    with smbclient.open_file(D + "\\f%02d.txt" % i, "w") as f: f.write("y")
smbclient.remove(D + "\\f00.txt")
b = ids()
moved = [n for n in a if n in b and a[n] != b[n]]
dupes = len(b) - len(set(b.values()))
st = smbclient.stat(D + "\\f10.txt")
same = st.st_ino == b["f10.txt"]
print("IDs: %d files, %d moved, %d duplicates, stat agrees %s -> %s" %
      (len(b), len(moved), dupes, same, "OK" if not moved and not dupes and same else "FAIL"))
