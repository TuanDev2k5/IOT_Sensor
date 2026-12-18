"""Install isolated, verified Android build tools under workspace .codex-tools.
Downloads official JDK/Gradle/Google artifacts. SDK licenses are accepted by this setup.
"""
from pathlib import Path
import concurrent.futures
import hashlib
import json
import os
import subprocess
import urllib.request
import xml.etree.ElementTree as ET
import zipfile

ROOT = Path(__file__).resolve().parents[3] / '.codex-tools' / 'android'
ROOT.mkdir(parents=True, exist_ok=True)

def read(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent':'IoT26-Android-Build/1.0'}), timeout=90) as response:
        return response.read()

def artifact(label, url, checksum, algorithm='sha256'):
    target = ROOT / (label + '.zip')
    if target.exists() and hashlib.new(algorithm, target.read_bytes()).hexdigest() == checksum:
        print(label + ': cached checksum OK', flush=True)
        return target
    print('Downloading ' + label, flush=True)
    digest = hashlib.new(algorithm)
    with urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent':'IoT26-Android-Build/1.0'}), timeout=120) as response, target.open('wb') as stream:
        while True:
            chunk = response.read(1024 * 1024)
            if not chunk:
                break
            stream.write(chunk)
            digest.update(chunk)
    if digest.hexdigest() != checksum:
        raise RuntimeError(label + ': checksum mismatch')
    print(label + ': verified', flush=True)
    return target

def extract(archive, dest, strip_prefix=''):
    dest.mkdir(parents=True, exist_ok=True)
    for entry in zipfile.ZipFile(archive).infolist():
        name = entry.filename
        if strip_prefix:
            if not name.startswith(strip_prefix):
                continue
            name = name[len(strip_prefix):]
        if not name:
            continue
        target = (dest / name).resolve()
        if not target.is_relative_to(dest.resolve()):
            raise RuntimeError('Archive path outside installation directory')
        if entry.is_dir():
            target.mkdir(parents=True, exist_ok=True)
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            with zipfile.ZipFile(archive).open(entry) as source, target.open('wb') as stream:
                while chunk := source.read(1024 * 1024):
                    stream.write(chunk)

def main():
    jdk_url = 'https://aka.ms/download-jdk/microsoft-jdk-17-windows-x64.zip'
    jdk = {'link':jdk_url, 'checksum':read(jdk_url+'.sha256sum.txt').decode().strip().split()[0]}
    gradle_url = 'https://downloads.gradle.org/distributions/gradle-8.9-bin.zip'
    gradle_hash = read(gradle_url + '.sha256').decode().strip().split()[0]
    repo = ET.fromstring(read('https://dl.google.com/android/repository/repository2-1.xml'))
    package = next(p for p in repo.findall('.//remotePackage') if p.attrib.get('path') == 'cmdline-tools;12.0')
    sdk = next(a for a in package.findall('archives/archive') if a.findtext('host-os') == 'windows').find('complete')
    sdk_url = 'https://dl.google.com/android/repository/' + sdk.findtext('url')
    sdk_hash = sdk.findtext('checksum')
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as pool:
        tasks = [pool.submit(artifact, 'jdk17', jdk['link'], jdk['checksum']),
                 pool.submit(artifact, 'gradle89', gradle_url, gradle_hash),
                 pool.submit(artifact, 'android_cmdtools12', sdk_url, sdk_hash, 'sha1')]
        jdk_zip, gradle_zip, sdk_zip = [task.result() for task in tasks]
    extract(jdk_zip, ROOT / 'jdk')
    extract(gradle_zip, ROOT / 'gradle')
    extract(sdk_zip, ROOT / 'sdk' / 'cmdline-tools' / '12.0', 'cmdline-tools/')
    java = next((ROOT / 'jdk').glob('*/bin/java.exe')).parent.parent
    env = os.environ.copy()
    env['JAVA_HOME'] = str(java)
    env['ANDROID_USER_HOME'] = str(ROOT/'android-user')
    (ROOT/'android-user').mkdir(exist_ok=True)
    sdk_root = ROOT / 'sdk'
    manager = sdk_root / 'cmdline-tools' / '12.0' / 'bin' / 'sdkmanager.bat'
    for args, answers, log_name in [(['--licenses'], 'y\n'*100, 'sdk-licenses.log'),
                                   (['platforms;android-35', 'build-tools;34.0.0', 'platform-tools'], 'y\n'*100, 'sdk-packages.log')]:
        with (ROOT/log_name).open('w', encoding='utf-8') as log:
            result = subprocess.run([str(manager), '--sdk_root='+str(sdk_root)] + args,
                                    input=answers, text=True, stdout=log, stderr=log, env=env)
        if result.returncode:
            raise RuntimeError('sdkmanager failed; see ' + str(ROOT/log_name))
    manifest = dict(java_home=str(java), sdk_root=str(sdk_root),
                    gradle=str(ROOT/'gradle'/'gradle-8.9'/'bin'/'gradle.bat'))
    (ROOT/'toolchain.json').write_text(json.dumps(manifest, indent=2), encoding='utf-8')
    print('ANDROID_TOOLCHAIN_READY', flush=True)

if __name__ == '__main__':
    main()
