import sys, math, re
sys.argv=['x']
exec(open('/home/claude/gen/audition.py').read())
exec(open('/home/claude/gen/presets.py').read())
TARGET={'PAD':-21.5,'BASS':-21.0,'ARP':-22.0,'LEAD':-21.0}
def regen():
    import subprocess
    exec(open('/home/claude/gen/presets.py').read(), globals())
    s=open('/home/claude/dream/dream/lanes.c').read()
    begin='/* the other lanes\' own presets (generated: gen/presets.py, levels matched by ear-free measurement) */\n'
    a=s.index(begin); b=s.index('static const lpreset_t *lane_list',a)
    s=s[:a]+begin+'/* PAD: four voices, no unison; BASS and LEAD: mono or legato, unison up to 2; ARP: three voices, plucks and keys */\n'+emit()+s[b:]
    open('/home/claude/dream/dream/lanes.c','w').write(s)
    r=subprocess.run('cd /home/claude/src/fm1-base && ln -sfn /home/claude/dream/dream dream && X0X_FONTSET=chakra X0X_FONT_DIRS=/home/claude/dream/dream/fonts python3 tools/build.py dream --host 2>&1 | grep -E " error" ; rm dream',shell=True,capture_output=True,text=True)
    if r.stdout.strip(): print(r.stdout)
