"""Execute the real test suite and record outcomes without hand-entered passes."""
import io
import json
import os
import platform
import subprocess
import sys
import time
import unittest
from datetime import datetime, timezone
from pathlib import Path

HERE=Path(__file__).resolve().parent

class RecordedResult(unittest.TextTestResult):
    def __init__(self,*args,**kwargs):
        super().__init__(*args,**kwargs)
        self.rows=[]
    def startTest(self,test):
        self.started=time.perf_counter()
        super().startTest(test)
    def row(self,test,status,detail=''):
        self.rows.append(dict(test=test.id(),status=status,detail=detail,seconds=time.perf_counter()-self.started))
    def addSuccess(self,test):
        self.row(test,'PASS')
        super().addSuccess(test)
    def addError(self,test,err):
        self.row(test,'ERROR',self._exc_info_to_string(err,test))
        super().addError(test,err)
    def addFailure(self,test,err):
        self.row(test,'FAIL',self._exc_info_to_string(err,test))
        super().addFailure(test,err)
    def addSkip(self,test,reason):
        self.row(test,'SKIP',reason)
        super().addSkip(test,reason)
    def addSubTest(self,test,subtest,err):
        if err is not None:
            self.row(subtest,'FAIL',self._exc_info_to_string(err,test))
        super().addSubTest(test,subtest,err)


def main():
    revision=subprocess.check_output(['git','rev-parse','HEAD'],cwd=HERE,text=True).strip()
    dirty=bool(subprocess.check_output(['git','status','--porcelain'],cwd=HERE,text=True).strip())
    stream=io.StringIO()
    suite=unittest.defaultTestLoader.discover(str(HERE),pattern='test_*.py')
    result=unittest.TextTestRunner(stream=stream,verbosity=2,resultclass=RecordedResult).run(suite)
    output=stream.getvalue()
    evidence=HERE/'evidence'
    evidence.mkdir(exist_ok=True)
    (evidence/'python-tests.txt').write_text(output,encoding='utf-8')
    metadata=dict(finished_utc=datetime.now(timezone.utc).isoformat(),git_commit=revision,
                  git_worktree_dirty=dirty,
                  python=platform.python_version(),platform=platform.platform(),
                  real_ccx_enabled=bool(os.environ.get('CCX_EXECUTABLE')),tests_run=result.testsRun,
                  failures=len(result.failures),errors=len(result.errors),skipped=len(result.skipped),tests=result.rows)
    (evidence/'test-results.json').write_text(json.dumps(metadata,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(output)
    return 0 if result.wasSuccessful() else 1

if __name__=='__main__': raise SystemExit(main())
