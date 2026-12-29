"""Build the self-contained Linux installer with the Go and Python toolchains."""
from pathlib import Path
import io, os, tarfile, hashlib, subprocess, sys, json
here=Path(__file__).resolve().parent
dest=Path(sys.argv[1]).resolve()
dest.mkdir(parents=True,exist_ok=True)
bundle={}
def run(*cmd,env=None):
    return subprocess.check_output(cmd,env=env,cwd=here)
for arch in ('amd64','arm64'):
    name='linux-'+arch+'/gamesaver-server'
    path=dest/name
    path.parent.mkdir(exist_ok=True)
    run('go','build','-trimpath','-buildvcs=false','-ldflags=-s -w','-o',str(path),'.',env=dict(os.environ,CGO_ENABLED='0',GOOS='linux',GOARCH=arch))
    bundle[name]=path.read_bytes()
bundle['install.sh']=(here/'install.sh').read_bytes().replace(b'\r\n',b'\n')
bundle['LICENSE']=(here.parent/'LICENSE').read_bytes()
licenses=[b'Go runtime\n'+(Path(run('go','env','GOROOT').decode().strip())/'LICENSE').read_bytes()]
for module in ('net','crypto','sys','text'):
    meta=json.loads(run('go','list','-m','-json','golang.org/x/'+module))
    licenses.append((meta['Path']+' '+meta['Version']+'\n').encode()+(Path(meta['Dir'])/'LICENSE').read_bytes())
bundle['THIRD-PARTY.txt']=b'\n\n'.join(licenses)
(dest/'SERVER-THIRD-PARTY.txt').write_bytes(bundle['THIRD-PARTY.txt'])
bundle['SHA256SUMS']=''.join(hashlib.sha256(data).hexdigest()+'  '+name+'\n' for name,data in bundle.items()).encode()
boot=b'''#!/bin/bash
set -euo pipefail
umask 077
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
folder=$(mktemp -d /var/tmp/gamesaver.XXXXXXXXXX)
trap 'case "$folder" in /var/tmp/gamesaver.??????????) rm -rf -- "$folder";; esac' EXIT
line=$(awk '$0=="__GAMESAVER_PAYLOAD__"{print NR+1;exit}' "$0")
tail -n +"$line" "$0" | tar -xz -C "$folder"
bash "$folder/install.sh" "$@"
exit $?
__GAMESAVER_PAYLOAD__
'''
out=dest/'GameSaver-Server.run'
with out.open('wb') as stream:
    stream.write(boot)
    import gzip
    with gzip.GzipFile(filename='',mtime=0,mode='wb',fileobj=stream,compresslevel=6) as gz:
        with tarfile.open(fileobj=gz,mode='w|') as tar:
            for name,data in bundle.items():
                info=tarfile.TarInfo(name)
                info.mode=0o755 if name.endswith(('gamesaver-server','.sh')) else 0o644
                info.size=len(data)
                tar.addfile(info,io.BytesIO(data))
out.chmod(0o755)
print(out.name,out.stat().st_size,hashlib.sha256(out.read_bytes()).hexdigest())
