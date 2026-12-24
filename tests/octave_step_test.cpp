#include <cstdio>
static inline int trOctaves (int t) { return t >= 0 ? t / 12 : -((-t + 11) / 12); }
static inline int trSemis (int t) { return t - 12 * trOctaves (t); }
static inline int trStepOctave (int cur, int dir)
{
    int o = trOctaves (cur);
    if (dir == 0) o = 0;
    else if (dir == 2) o = o >= 4 ? -4 : o + 1;
    else o = o + dir < -4 ? -4 : (o + dir > 4 ? 4 : o + dir);
    return o * 12 + trSemis (cur);
}
int main(){ int bad=0; auto chk=[&](bool c,const char*m){ if(!c){++bad;std::printf("FAIL %s\n",m);} };
 for(int semi=0;semi<12;++semi){
  // ±1: πάνω μέχρι +4, κάτω μέχρι -4
  int t=-4*12+semi; for(int i=0;i<8;++i){ int n=trStepOctave(t,1); chk(trOctaves(n)==trOctaves(t)+1&&trSemis(n)==semi,"up"); t=n; }
  chk(trOctaves(t)==4,"top"); chk(trStepOctave(t,1)==t,"stop at +4");
  for(int i=0;i<8;++i){ int n=trStepOctave(t,-1); chk(trOctaves(n)==trOctaves(t)-1&&trSemis(n)==semi,"down"); t=n; }
  chk(trOctaves(t)==-4,"bottom"); chk(trStepOctave(t,-1)==t,"stop at -4");
  // κύκλος 2: -4..+4 και πάλι -4, +1 κάθε φορά
  t=-4*12+semi; int seen=0; for(int i=0;i<9;++i){ chk(trOctaves(t)==-4+i,"cycle seq"); t=trStepOctave(t,2); ++seen; } chk(trOctaves(t)==-4,"wrap to -4");
  chk(trStepOctave(3*12+semi,0)==semi,"reset"); }
 chk(trStepOctave(-2,1)==10,"-2 -> 10 (octave -1 -> 0)"); chk(trStepOctave(-2,2)==10,"click -1 -> 0");
 std::printf(bad?"%d αποτυχίες\n":"OK\n",bad); return bad?1:0; }
