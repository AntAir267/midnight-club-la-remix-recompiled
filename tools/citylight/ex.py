import sys,os,glob
sys.path.insert(0,'../formats')
from angelfmt import *
# ex.py MC3_GAME_DIR [REMIX_PSPASSET.DAT]: MC3_GAME_DIR is the folder of the player's MC3 copy holding assets_x.dat*; Remix's pack defaults to
# the port's own install (~/.local/share/mclr-native).
if len(sys.argv) < 2: sys.exit('usage: ex.py MC3_GAME_DIR [REMIX_PSPASSET.DAT]')
mc3 = sys.argv[1]
remix = sys.argv[2] if len(sys.argv) > 2 else os.path.expanduser('~/.local/share/mclr-native/game/PSP_GAME/USRDIR/PSPASSET.DAT')
mc3_packs = sorted(glob.glob(os.path.join(mc3, 'assets_x.dat*')))
if not mc3_packs: sys.exit('no assets_x.dat in ' + mc3)
for path,pre in [(remix,'r_')]+[(x,'m_') for x in mc3_packs]:
    f=open(path,'rb');m,e,nb=read_toc(f);n=decode_names(m,e,nb);seen=set()
    for x,ent in zip(n,e):
        b=os.path.basename(x)
        if x.startswith('resources/city/') and (b.startswith('tokyo_') or (b.startswith('la_') and pre=='r_')) and x.endswith(('psppck','xbck')) and not any(k in b for k in('_fog','_mini','_bnd','traffic','peds')) and b not in seen:
            seen.add(b);open('x/'+pre+b,'wb').write(unpack(f,ent))
