import re
TOK=re.compile(r'\s*(\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+)')
class Sym(str): pass
def parse(s):
    stack=[[]]
    for m in TOK.finditer(s):
        t=m.group(1)
        if t=='(':
            stack.append([])
        elif t==')':
            x=stack.pop(); stack[-1].append(x)
        elif t.startswith('"'):
            stack[-1].append(t[1:-1].replace('\\"','"').replace('\\\\','\\'))
        else:
            stack[-1].append(Sym(t))
    return stack[0]
def dump(x,ind=0):
    if isinstance(x,list):
        if all(not isinstance(i,list) for i in x):
            return '('+' '.join(atom(i) for i in x)+')'
        out='('
        first=True
        for i in x:
            if isinstance(i,list):
                out+='\n'+'  '*(ind+1)+dump(i,ind+1)
            else:
                out+=('' if first else ' ')+atom(i)
            first=False
        return out+')'
    return atom(x)
def atom(i):
    if isinstance(i,Sym): return str(i)
    if isinstance(i,(int,float)):
        return fmt(i)
    return '"'+str(i).replace('\\','\\\\').replace('"','\\"')+'"'
def fmt(v):
    if isinstance(v,int): return str(v)
    s=('%.4f'%v).rstrip('0').rstrip('.')
    return '0' if s in('-0','') else s
def find(x,key):
    return [i for i in x if isinstance(i,list) and i and i[0]==key]
def find1(x,key):
    r=find(x,key); return r[0] if r else None
