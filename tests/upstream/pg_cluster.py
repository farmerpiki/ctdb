"""Isolated PostgreSQL lifecycle shared by differential runners."""
from contextlib import contextmanager, ExitStack
from dataclasses import dataclass
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ENV = {k:v for k,v in os.environ.items() if not k.startswith('PG')}
def run(args):
    try:
        return subprocess.run(list(map(str,args)),check=True,text=True,stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE,env=ENV,timeout=120).stdout
    except subprocess.CalledProcessError as error:
        error.add_note(error.stderr or 'No subprocess diagnostics')
        raise

@dataclass(frozen=True)
class Cluster:
    root: Path
    socket: Path
    port: int
    @property
    def connection_info(self):
        host=str(self.socket).replace('\\','\\\\').replace("'","\\'")
        return f"host='{host}' port={self.port} dbname=postgres user=ctdb_test"

@contextmanager
def cluster(initdb,pg_ctl,*,prefix='ctdb-pg-',port=55443,root=None):
    with ExitStack() as stack:
        if root is None:root=stack.enter_context(tempfile.TemporaryDirectory(dir='/dev/shm',prefix=prefix))
        root=Path(root);data=root/'data';socket=root/'socket';socket.mkdir(mode=0o700)
        started=False
        try:
            run([initdb,'-D',data,'--no-locale','-E','UTF8','-A','trust','--username=ctdb_test'])
            run([pg_ctl,'-D',data,'-l',root/'server.log','-o',f"-F -h '' -k {shlex.quote(str(socket))} -p {port}",'-w','start'])
            started=True
            yield Cluster(root,socket,port)
        finally:
            # pg_ctl may time out after starting the server. Its PID file then
            # requires cleanup even though the command did not return success.
            if started or (data/'postmaster.pid').exists():
                run([pg_ctl,'-D',data,'-m','fast','-w','stop'])

@contextmanager
def connected_cluster(initdb,pg_ctl,connection_factory,**options):
    with cluster(initdb,pg_ctl,**options) as server:
        connection=connection_factory(server.connection_info)
        try:yield server,connection
        finally:connection.close()
