import socket,sys,time
d=open(sys.argv[1],'rb').read()
for n in range(180):
    try: s=socket.create_connection((sys.argv[2],9090),5)
    except OSError as e: time.sleep(3); continue
    s.sendall(d); s.shutdown(socket.SHUT_WR); s.settimeout(5)
    try: print('reply',s.recv(200))
    except OSError as e: print('no reply',e)
    print('sent',len(d),'after',n,'refusals'); break
else: sys.exit('loader never accepted')
