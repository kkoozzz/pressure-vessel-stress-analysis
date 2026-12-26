"""Run and preserve a portable DN500 numerical verification record.

Use --baseline to reproduce the committed old adapter in an ASCII temporary
folder. Its input path workaround is recorded and does not fix its numerics.
"""
from __future__ import annotations
import argparse
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import tempfile
from dataclasses import asdict
from datetime import datetime, timezone
from pathlib import Path

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
MODULE=ROOT/'src'/'OperatorsModel'
sys.path.insert(0,str(MODULE))
from calculix_solver import CalculiXAdapter
from calculix_results import parse_calculix_results
from parameter_settings import ParameterSettings


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--executable',default=os.environ.get('CCX_EXECUTABLE','ccx'))
    parser.add_argument('--baseline',action='store_true')
    parser.add_argument('--evidence',type=Path,default=HERE/'evidence')
    parser.add_argument('--pressure', type=float, help='Uniform net pressure in MPa for an independent run')
    args=parser.parse_args()
    if args.pressure is not None and (args.baseline or args.evidence.resolve() == (HERE/'evidence').resolve()):
        parser.error('Use a separate --evidence directory and omit --baseline for custom pressure.')
    args.evidence.mkdir(parents=True,exist_ok=True)
    settings=ParameterSettings.from_file(HERE/'dn500_closed_end.json')
    if args.pressure is not None:
        settings.config['load_cases'][0]['internal_pressure_MPa'] = args.pressure
    with tempfile.TemporaryDirectory(prefix='pv_benchmark_') as directory:
        temporary=Path(directory)
        if args.baseline:
            reference='67fe49de97cfa0c9459d69f710047d97b8740101'
            source=subprocess.check_output(['git','show',reference+':05_软件开发成果/SourceCode/OperatorsModel/calculix_solver.py'],cwd=ROOT)
            old=temporary/'old_adapter.py'
            old.write_bytes(source)
            spec=importlib.util.spec_from_file_location('old_adapter',old)
            module=importlib.util.module_from_spec(spec)
            sys.modules[spec.name]=module
            spec.loader.exec_module(module)
            mesh=temporary/'mesh.inp'
            shutil.copyfile((settings.source_directory/Path(settings.config['model']['model_file'])).resolve(),mesh)
            settings.config['model']['model_file']=str(mesh)
            # Baseline constructor does not understand boundary_mode. It retains
            # its original hardcoded constraints and missing end traction.
            adapter=module.CalculiXAdapter(settings,work_directory=temporary,executable=args.executable)
            result=adapter.run('baseline')
            prefix='before'
            data=result.to_dict()
            data['baseline_git_commit']=reference
            data['reproduction_note']='ASCII mesh copy used only to bypass old absolute INCLUDE path failure. Old boundary conditions and old parser retained.'
            run_directory=temporary
            trusted=parse_calculix_results(temporary/'baseline.dat',temporary/'baseline.frd')
            data['old_boundary_conditions_with_correct_parser'] = dict(
                max_displacement_mm=trusted.max_displacement_mm,
                max_von_mises_stress_MPa=trusted.max_von_mises_stress_MPa,section=trusted.section)
            for suffix in ('.frd','.dat'):
                shutil.copyfile(temporary/('baseline'+suffix),args.evidence/('baseline'+suffix))
        else:
            adapter=CalculiXAdapter(settings,work_directory=temporary/'runs',executable=args.executable)
            result=adapter.run('dn500')
            prefix='after'
            data=result.to_dict()
            run_directory=Path(result.work_directory)
            # Preserve complete raw files for independent re-parsing.
            for suffix in ('.frd','.dat','.sta'):
                source=run_directory/(result.job_name+suffix)
                if source.exists(): shutil.copyfile(source,args.evidence/('dn500'+suffix))
            shutil.copyfile(result.nodal_file,args.evidence/'result_dn500.csv')
            shutil.copyfile(run_directory/(result.job_name+'_mesh.inp'),args.evidence/'dn500_mesh.inp')
        # Portable evidence contains relative artifact names, with no usernames
        # or local installation paths. Original inputs contain only relative includes.
        for key in ('work_directory','dat_file','frd_file','nodal_file'):
            if key in data: data[key]='.' if key=='work_directory' else Path(data[key]).name
        if args.pressure is not None:
            data['uniform_net_pressure_MPa'] = args.pressure
        data['finished_utc']=datetime.now(timezone.utc).isoformat()
        if (run_directory/'ccx.log').exists():
            lines = (run_directory/'ccx.log').read_text(encoding='utf-8',errors='replace').splitlines()
            data['solver'] = next((line.strip().split(',')[0].replace(' Version ', ' ')
                                   for line in lines if 'CalculiX Version ' in line), 'CalculiX (version unknown)')
        else:
            data['solver'] = 'CalculiX (version unknown)'
        (args.evidence/(prefix+'.json')).write_text(json.dumps(data,ensure_ascii=False,indent=2,allow_nan=False)+'\n',encoding='utf-8')
        shutil.copyfile(run_directory/(result.job_name+'.inp'),args.evidence/(prefix+'.inp'))
        # Remove the baseline's absolute include path from its archived input.
        if args.baseline:
            p=args.evidence/(prefix+'.inp')
            # Keep the old deck relocatable even for a custom evidence directory.
            shutil.copyfile(mesh, args.evidence/'baseline_mesh.inp')
            text=p.read_text(encoding='ascii').replace(mesh.as_posix(),'baseline_mesh.inp')
            p.write_text(text,encoding='ascii')
        if (run_directory/'ccx.log').exists():
            shutil.copyfile(run_directory/'ccx.log',args.evidence/(prefix+'-ccx.txt'))
        else:
            # Old adapter did not persist stdout. Preserve an explicit statement.
            (args.evidence/(prefix+'-ccx.txt')).write_text('Old adapter did not persist solver stdout. See before.json and source at baseline_git_commit.\n',encoding='utf-8')
        print(json.dumps(data,ensure_ascii=False,indent=2))
    return 0

if __name__=='__main__':
    raise SystemExit(main())
