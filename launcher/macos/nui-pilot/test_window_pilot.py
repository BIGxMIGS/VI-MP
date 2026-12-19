import json
import subprocess
import unittest
from window_pilot import resolve
class PilotSelectionTests(unittest.TestCase):
    def test_emits_exact_owner_and_measured_bounds(self):
        calls=[]
        def run(args,**kwargs):
            calls.append(args)
            return subprocess.CompletedProcess(args,0,json.dumps({"pid":21,"windowID":10,"frameQuartzPoints":[42,35,800,450]}).encode())
        args=resolve({"probe":"/trusted/Identity","wine":"/trusted/Wine","group":20,"birth":100},
                     (1600,900,4,48,4,4),run=run)
        self.assertEqual(calls,[["/trusted/Identity","--probe","20","100","/trusted/Wine"]])
        self.assertEqual(args,("--pid",21,"--window-id",10,"--content-insets",24.0,2.0,2.0,2.0,"--pin-size",800,450))
    def test_fails_closed_without_consistent_geometry(self):
        def run(args,**kwargs):
            return subprocess.CompletedProcess(args,0,json.dumps({"pid":21,"windowID":10,"frameQuartzPoints":[0,0,900,450]}).encode())
        cfg={"probe":"/trusted/Identity","wine":"/trusted/Wine","group":20,"birth":100}
        self.assertIsNone(resolve(cfg,(1600,900,4,48,4,4),run=run))
        self.assertIsNone(resolve(cfg,None,run=lambda *a,**k:self.fail("unmeasured probe")))
if __name__=="__main__": unittest.main()
