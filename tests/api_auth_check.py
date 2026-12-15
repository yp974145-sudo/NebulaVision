"""本机API集成检查；读取单独的本机账号文件，不打印密码和令牌。"""
import json,urllib.request,urllib.error,sys,time
from pathlib import Path
base='http://127.0.0.1:18880'
def call(path,body=None,token=''):
 headers={'Content-Type':'application/json'}
 if token:headers['Authorization']='Bearer '+token
 req=urllib.request.Request(base+path,data=None if body is None else json.dumps(body).encode(),headers=headers)
 try:
  with urllib.request.urlopen(req,timeout=10) as res:return res.status,json.load(res)
 except urllib.error.HTTPError as e:return e.code,json.load(e)
accounts=json.loads(Path(sys.argv[1]).read_text(encoding='utf-8-sig'))
assert call('/api/events')[0]==401
assert call('/api/login')[0]==405
assert call('/api/login',{})[0]==400
assert call('/api/login',{'username':accounts['admin']['username'],'password':'wrong-test-value'})[0]==401
tokens={}
for role in ['admin','viewer']:
 code,data=call('/api/login',accounts[role]);assert code==200,(role,code);tokens[role]=data['token']
 assert data["username"]==accounts[role]["username"] and data["userId"].isdigit()
 assert data["token"] and 2<=data["expiresIn"]<=86400
 code,me=call("/api/me",token=tokens[role])
 assert code==200 and me["id"]==data["userId"] and me["admin"]==(role=="admin")
for role, token in tokens.items():
 for table, field in [('events','occurredAt'),('recordings','startedAt')]:
  path='/api/'+table
  assert call(path+'?page=0',token=token)[0]==400
  code,data=call(path+'?size=1&page=1000000',token=token)
  assert code==200 and data['page']==data['pages']==max(1,data['total'])
  assert len(data[table])==min(1,data['total'])
  if data[table]:
   day=data[table][0][field][:10]
   code,filtered=call(path+'?date='+day,token=token)
   assert code==200 and filtered[table] and filtered['total']<=data['total']
   assert all(item[field][:10]==day for item in filtered[table])
 assert call('/api/cameras/source',{},token)[0]==405
assert call('/api/events?size=0',token=tokens['admin'])[0]==400
assert call('/api/events?date=not-a-date',token=tokens['admin'])[0]==400
assert call('/api/events',token=tokens['admin'])[0]==200
assert call('/api/camera?id='+sys.argv[2],token=tokens['viewer'])[0]==403
assert call('/api/camera?id='+sys.argv[2],token=tokens['admin'])[0]==200
assert call('/api/logout',{},tokens['viewer'])[0]==200
assert call('/api/events',token=tokens['viewer'])[0]==401
if '--expiry' in sys.argv:
 time.sleep(3);assert call('/api/events',token=tokens['admin'])[0]==401
else:
 assert call('/api/logout',{},tokens['admin'])[0]==200
print('PASS: login, bad password, unauthenticated, forbidden resource, admin access, logout, pagination, dates, method and parameter errors'+(', expiry' if '--expiry' in sys.argv else ''))
