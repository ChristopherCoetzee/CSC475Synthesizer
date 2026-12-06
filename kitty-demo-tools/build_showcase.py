#!/usr/bin/env python3
"""Split four aligned 40 s KITTY recordings and build a static showcase."""
import argparse
from pathlib import Path
from html import escape
import numpy as np
import soundfile as sf
from scipy.signal import stft
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

CASES = [
 ('01-silence','Unmodulated baseline','No voice input','Digital silence; sustained MIDI note begins at 0.5 s. Reference for cases 02–08.'),
 ('02-quiet-ah','RMS → FM depth: low','Quiet ahhh','Identical vowel excerpt in cases 02–04; target active RMS 0.02. Expected: low FM depth and limited sideband energy.'),
 ('03-medium-ah','RMS → FM depth: medium','Medium ahhh','Target active RMS 0.05. Expected: intermediate FM depth. Shared reference for centroid (05–06) and flatness (07) comparisons.'),
 ('04-loud-ah','RMS → FM depth: high','Loud ahhh','Target active RMS 0.09. Expected: increased FM sideband energy relative to 02–03.'),
 ('05-dark-vowel','Spectral centroid → cutoff: low','Dark vowel (u)','Target active RMS 0.05. Expected: lower effective cutoff relative to 03 and 06, with greater attenuation of upper partials.'),
 ('06-bright-vowel','Spectral centroid → cutoff: high','Bright vowel (i)','Target active RMS 0.05. Expected: higher effective cutoff relative to 05, with greater upper-partial energy.'),
 ('07-shaped-noise','Spectral flatness → resonance','Synthetic shaped noise','RMS and centroid approximately matched to 03; flatness increased. Expected: reduced resonance boost and less emphasis near cutoff.'),
 ('08-vowel-transition','Dynamic voice modulation','u → a → u','Edited human vowel sequence. Expected: time-varying cutoff and resonance; illustrates continuous mapping and smoothing.'),
]
LABELS={'input':'Voice input','saw':'Saw output','square':'Square output','sine':'Sine output'}
CREDITS='Human vowels: Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo, <a href="https://doi.org/10.5281/zenodo.1442513">VocalSet: A Singing Voice Dataset</a> (2018), <a href="https://creativecommons.org/licenses/by/4.0/">CC BY 4.0</a>. Source copies: <a href="https://github.com/mblackman/vocalset-vowel-voicebanks/tree/main/source/vocalset">VocalSet Vowel Voicebanks</a>, singer f1, long_straight_a/u/i. Excerpts were trimmed, level-scaled, faded, combined with silence and edited into a transition. Case 07 is synthetic shaped noise, not a human recording.'

def plot(x, sr, dst):
    f,t,z=stft(x.T,fs=sr,window='hann',nperseg=2048,noverlap=1536,axis=-1,boundary='zeros',padded=True,scaling='spectrum')
    # Average channel power, then convert to common peak-amplitude-referenced dBFS.
    power=np.mean(abs(z)**2,axis=0)
    power[1:-1]*=4
    db=10*np.log10(np.maximum(power,1e-12))
    keep=f<=10000
    fig,ax=plt.subplots(figsize=(4.1,2.65),layout='constrained')
    im=ax.pcolormesh(t,f[keep]/1000,db[keep],shading='auto',cmap='magma',vmin=-90,vmax=0,rasterized=True)
    ax.set(xlim=(0,5),ylim=(0,10),xlabel='Time (s)',ylabel='Frequency (kHz)',xticks=[0,1,2,3,4,5],yticks=[0,2,4,6,8,10])
    fig.colorbar(im,ax=ax,ticks=[-90,-60,-30,0],label='dBFS')
    fig.savefig(dst,dpi=125,facecolor='white'); plt.close(fig)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    for k in LABELS:p.add_argument('--'+k,required=True,type=Path)
    p.add_argument('--out',type=Path,default=Path('docs/kitty-demo'))
    a=p.parse_args(); out=a.out; out.mkdir(parents=True,exist_ok=True)
    signals={}
    for k in LABELS:
        path=getattr(a,k); x,sr=sf.read(path,always_2d=True)
        if len(x)!=40*sr: raise ValueError(f'{path}: expected exactly 40 s, got {len(x)/sr:.6f}')
        if not np.isfinite(x).all(): raise ValueError(f'{path}: nonfinite samples')
        if k!='input' and (np.max(abs(x))==0 or np.max(abs(x))>=1): raise ValueError(f'{path}: silent or full-scale output')
        signals[k]=(x,sr)
    sections=[]
    for i,(slug,title,tag,desc) in enumerate(CASES):
        folder=out/'media'/slug; folder.mkdir(parents=True,exist_ok=True); cards=[]
        for k,label in LABELS.items():
            x,sr=signals[k]; clip=x[i*5*sr:(i+1)*5*sr]; wav=folder/f'{k}.wav'; png=folder/f'{k}.png'
            sf.write(wav,clip,sr,subtype='PCM_24'); plot(clip,sr,png)
            rel=f'media/{slug}/{k}'
            cards.append(f'<div class="sample"><h3>{label}</h3><audio controls preload="none" src="{rel}.wav" aria-label="{escape(title)} — {label}"></audio><a class="plot" href="{rel}.png"><img loading="lazy" src="{rel}.png" alt="{escape(title)} — {label} spectrogram"></a><a class="download" href="{rel}.wav" download>WAV</a></div>')
        sections.append(f'<section id="{slug}"><div class="eyebrow">CASE {i+1:02d} · {i*5}–{(i+1)*5} s · {escape(tag)}</div><h2>{escape(title)}</h2><p>{escape(desc)}</p><div class="grid">'+''.join(cards)+'</div></section>')
    nav=''.join(f'<a href="#{slug}">{i+1:02d} {escape(tag)}</a>' for i,(slug,_,tag,_) in enumerate(CASES))
    page='''<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1"><title>KITTY | Voice mapping demonstrations</title><style>
*{box-sizing:border-box}body{margin:0;background:#f3f4f7;color:#1c2230;font:16px/1.6 system-ui,sans-serif}main{max-width:1440px;margin:auto;padding:36px 24px 60px}header{background:#141923;color:#f5f6fb;padding:36px;border-radius:16px}h1{font-size:clamp(2rem,4vw,3.6rem);margin:0;letter-spacing:-.04em;line-height:1.1}header p{max-width:800px;color:#c5cfdd}a{color:#244c89}header a{color:#d1e1ff}nav{display:flex;flex-wrap:wrap;gap:8px;margin:24px 0}nav a{font-size:.84rem;text-decoration:none;background:#fff;border:1px solid #dce0e8;border-radius:6px;padding:6px 10px}section,.notes{background:#fff;border:1px solid #dce0e8;border-radius:12px;padding:24px;margin:18px 0;scroll-margin-top:15px}.eyebrow{font-size:.75rem;font-weight:700;letter-spacing:.09em;color:#596a81}h2{margin:4px 0;font-size:1.65rem;line-height:1.2}section p{margin:8px 0 18px;color:#505a69}.grid{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:12px}.sample{border:1px solid #dce0e8;border-radius:8px;min-width:0;padding:10px;background:#fafbfc}.sample:first-child{border-top:3px solid #315d92}.sample h3{font-size:.98rem;margin:0 0 8px}audio{width:100%;height:42px}img{display:block;width:100%;height:auto}.download{font-size:.8rem}footer{font-size:.9rem;color:#505a69;margin-top:28px}code{font-size:.9em}.mapping-index{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;margin:16px 0}.mapping-index>div{border-left:3px solid #315d92;padding:6px 12px;background:#f5f7fa}.mapping-index strong,.mapping-index span,.mapping-index small{display:block}.mapping-index small,.method{color:#505a69}.settings{display:flex;flex-wrap:wrap;gap:8px 20px;font-size:.9rem} @media(max-width:1050px){.grid{grid-template-columns:repeat(2,minmax(0,1fr))}}@media(max-width:560px){main{padding:14px}header,section,.notes{padding:16px}.grid{grid-template-columns:1fr}}
</style></head><body><main><header><div class="eyebrow" style="color:#a5b8d4">CSC 475 · Voice-controlled synthesizer</div><h1>KITTY</h1><p>Voice-to-synth mapping demonstrations across eight input conditions and three oscillator waveforms.</p><div class="settings"><span>8 cases</span><span>24 synth clips</span><span>32 audio files</span><span>32 spectrograms</span></div></header>'''
    page+='<div class="notes"><h2>Mapping comparisons</h2><div class="mapping-index"><div><strong>RMS → FM depth</strong><span><a href="#02-quiet-ah">02</a> · <a href="#03-medium-ah">03</a> · <a href="#04-loud-ah">04</a></span><small>Fixed source; varying RMS</small></div><div><strong>Spectral centroid → filter cutoff</strong><span><a href="#05-dark-vowel">05</a> · <a href="#03-medium-ah">03</a> · <a href="#06-bright-vowel">06</a></span><small>Varying vowel; matched target RMS</small></div><div><strong>Spectral flatness → filter resonance</strong><span><a href="#03-medium-ah">03</a> · <a href="#07-shaped-noise">07</a></span><small>Approx. matched RMS and centroid</small></div><div><strong>Dynamic modulation</strong><span><a href="#08-vowel-transition">08</a></span><small>Time-varying vowel sequence</small></div></div><p class="method">Reference: <a href="#01-silence">01 · No voice input</a>. Mappings remain active concurrently; expected effects are not direct measurements of internal parameters. Recording levels preserved. Spectrograms: 2,048-point Hann window, 512-sample hop, 0–10 kHz, −90 to 0 dBFS.</p><p><strong>Recording setup:</strong> Logic C4 (MIDI 72; about 523 Hz), one sustained note starting at 0.5 s, FM frequency 104.36 Hz, base FM depth 0, low-pass cutoff about 506.4 Hz, base resonance 1, amp ADSR 0.1/0.1/1/0.1, mod ADSR 0.1/0.1/0.1/0.1, live voice control. Waveform changed between bounces; other settings intended to remain fixed.</p></div><nav aria-label="Jump to case">'+nav+'</nav>'+''.join(sections)+'<footer><h2>Audio attribution</h2><p>'+CREDITS+'</p><p>Synth outputs are recordings of KITTY, not simulated outputs.</p></footer></main><script>document.addEventListener("play",e=>{if(e.target.tagName==="AUDIO")document.querySelectorAll("audio").forEach(a=>{if(a!==e.target)a.pause()})},true)</script></body></html>'
    (out/'index.html').write_text(page,encoding='utf-8')
    (out/'README.md').write_text('# KITTY voice mapping demonstrations\n\nOpen `index.html` locally or via GitHub Pages. Eight five-second cases, each with the input and three real KITTY output recordings. All WAV files retain the original level and sample rate. Plots share one time/frequency/dBFS scale. These are demonstrations of concurrent mappings, not isolated parameter measurements.\n\n## Mapping comparisons\n\n- RMS → FM depth: cases 02–04; identical vowel, varying RMS.\n- Spectral centroid → cutoff: cases 05, 03, 06; matched target RMS.\n- Spectral flatness → resonance: cases 03 and 07; approximately matched RMS and centroid.\n- Dynamic modulation: case 08.\n- Baseline: case 01.\n\n## Attribution\n\nVocalSet: A Singing Voice Dataset (Julia Wilkins, Prem Seetharaman, Alison Wahl, Bryan Pardo, 2018), https://doi.org/10.5281/zenodo.1442513 — CC BY 4.0, https://creativecommons.org/licenses/by/4.0/. Source copies: https://github.com/mblackman/vocalset-vowel-voicebanks/tree/main/source/vocalset (f1_long_straight_a/u/i.wav). Trimmed, faded, level-scaled, rearranged and combined with silence. Case 07 is synthetic noise.\n',encoding='utf-8')
    print(f'Built {len(CASES)} cases: {out.resolve()}')
if __name__=='__main__':main()
