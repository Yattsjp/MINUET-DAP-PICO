import sys,os
sys.path.insert(0,os.path.dirname(__file__))
from sexp import *
SYMDIR='/usr/share/kicad/symbols'
_cache={}
def load_lib(path):
    if path not in _cache: _cache[path]=parse(open(path).read())[0]
    return _cache[path]
def get_symbol(lib,name,path=None):
    L=load_lib(path or f'{SYMDIR}/{lib}.kicad_sym')
    syms={s[1]:s for s in find(L,'symbol')}
    s=syms[name]
    ext=find1(s,'extends')
    if ext:
        base=[list(i) if isinstance(i,list) else i for i in syms[ext[1]]]
        import copy
        base=copy.deepcopy(syms[ext[1]])
        base[1]=name
        # replace properties from derived
        props={p[1]:p for p in find(s,'property')}
        for i,it in enumerate(base):
            if isinstance(it,list) and it and it[0]=='property' and it[1] in props:
                base[i]=props.pop(it[1])
        for p in props.values(): base.append(p)
        # rename sub symbols
        for it in base:
            if isinstance(it,list) and it and it[0]=='symbol':
                it[1]=it[1].replace(ext[1],name,1)
        s=base
    return s
def pins(sym):
    """returns list of dict(unit,num,name,x,y,angle,len,type)"""
    out=[]
    for sub in find(sym,'symbol'):
        parts=sub[1].rsplit('_',2); unit=int(parts[1])
        for p in find(sub,'pin'):
            at=find1(p,'at'); ln=find1(p,'length')
            out.append(dict(unit=unit,type=str(p[1]),num=find1(p,'number')[1],name=find1(p,'name')[1],
                x=float(at[1]),y=float(at[2]),a=float(at[3]) if len(at)>3 else 0,len=float(ln[1]),hide=any(i=='hide' for i in p)))
    return out
