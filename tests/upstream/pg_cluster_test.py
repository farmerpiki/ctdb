"""Fault-injection coverage for the shared PostgreSQL lifecycle."""
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import Mock, patch
import pg_cluster

class ClusterLifecycleTests(unittest.TestCase):
    def setUp(self):
        self.directory=tempfile.TemporaryDirectory(dir='/dev/shm',prefix='ctdb-cluster-lifecycle-')
        self.addCleanup(self.directory.cleanup)
        self.root=Path(self.directory.name)
        self.calls=[]
        self.connection=Mock()
        self.connection.close.side_effect=lambda:self.calls.append('close')
        self.factory=Mock(return_value=self.connection)
        self.commands=patch.object(pg_cluster,'run',side_effect=self.run_command)
        self.commands.start();self.addCleanup(self.commands.stop)
    def run_command(self,args):
        if args[0]=='initdb':(self.root/'data').mkdir();self.calls.append('init')
        elif args[-1]=='start':self.calls.append('start')
        elif args[-1]=='stop':self.calls.append('stop')
    def connected(self):
        return pg_cluster.connected_cluster('initdb','pg_ctl',self.factory,root=self.root)
    def test_success_closes_connection_before_stopping_server(self):
        with self.connected() as (server,connection):
            self.assertIs(connection,self.connection)
            self.assertEqual(server.root,self.root)
            self.assertIn("host='",server.connection_info)
        self.assertEqual(self.calls,['init','start','close','stop'])
    def test_connection_failure_stops_server(self):
        self.factory.side_effect=RuntimeError('connection')
        with self.assertRaisesRegex(RuntimeError,'connection'):
            with self.connected():self.fail('must not enter')
        self.assertEqual(self.calls,['init','start','stop'])
    def test_query_failure_closes_and_stops(self):
        with self.assertRaisesRegex(RuntimeError,'query'):
            with self.connected():raise RuntimeError('query')
        self.assertEqual(self.calls,['init','start','close','stop'])
    def test_close_failure_still_stops_server(self):
        self.connection.close.side_effect=RuntimeError('close')
        with self.assertRaisesRegex(RuntimeError,'close'):
            with self.connected():pass
        self.assertEqual(self.calls,['init','start','stop'])
    def test_partial_start_failure_stops_existing_server(self):
        def command(args):
            self.run_command(args)
            if args[-1]=='start':
                (self.root/'data/postmaster.pid').write_text('123\n')
                raise subprocess.TimeoutExpired('pg_ctl',120)
        pg_cluster.run.side_effect=command
        with self.assertRaises(subprocess.TimeoutExpired):
            with self.connected():self.fail('must not enter')
        self.assertEqual(self.calls,['init','start','stop'])
    def test_init_failure_never_starts_server(self):
        pg_cluster.run.side_effect=RuntimeError('init')
        with self.assertRaisesRegex(RuntimeError,'init'):
            with self.connected():self.fail('must not enter')
        self.factory.assert_not_called()

if __name__=='__main__':unittest.main()
