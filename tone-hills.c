/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 *
 * Tone Hills: a real-time picture of sound, built around hearing.
 *
 * One file, no libraries, no memory allocation. All the working state is in
 * one block, `th`, so there is one picture per copy of the engine.
 * Inspired by the README and conference demo of LibQuincy by Demetri Spanos;
 * written from scratch, as no LibQuincy source has been published.
 *
 *
 * HOW TO USE IT
 *
 *   th_init(48000);                            once, with your sample rate
 *
 *   float *left  = th_input(0);                as sound arrives
 *   float *right = th_input(1);
 *   ... write up to 8192 samples to each, from -1 to 1 ...
 *   th_feed(count);
 *
 *   th_render(800, 600, 55, 8000, TH_ALL, 3);  whenever you want a picture
 *   ... show 800 x 600 RGBA pixels, starting at th_pixels() ...
 *
 * For mono sound, write the same samples to both ears. Feed and draw as often
 * as you like, in any order: the two don't have to keep in step.
 *
 * From JavaScript, these are functions on the WebAssembly module's exports.
 * Those that return a pointer give a byte offset into its memory:
 *
 *   const left = new Float32Array(engine.memory.buffer, engine.th_input(0), 8192);
 *
 * From C, put #include "tone-hills.c" in one of your files. It needs GCC or
 * Clang, for their vector types, and a little-endian machine, which nearly
 * all are. It is not safe to call from two threads at once.
 *
 * You don't have to draw: th_heights(), th_sides(), th_notes(),
 * th_expected_notes(), th_pulse() and th_harmony_count() give the numbers.
 *
 *
 * HOW IT WORKS
 *
 *   sound -> resonators -> gain control -> peaks -> harmony -> pixels
 *                                             \--> notes to expect next
 *
 * The range of hearing is split into BANDS narrow bands, 72 to the octave.
 * Each has a resonator, which rings when its pitch is in the sound. Every HOP
 * samples (5.3 ms at 48,000 Hz) analyse_step() reads how hard each is ringing
 * and works out everything else. th_render() then draws the latest results.
 *
 * WORDS USED BELOW
 *
 *   band       one of the 768 pitches measured; 6 to a semitone
 *   semitone   one key on a piano; semitone 0 here is the A at 13.75 Hz
 *   step       one round of analysis, every HOP samples
 *   line       one row of the scrolling history, every 2 steps
 *   note step  one entry in the memory of notes, every 15 steps (80 ms)
 *   ear        0 is left, 1 is right
 *
 * Many values glide towards a target, written: value += rate * (target - value).
 * A small rate glides slowly. glide_rate(seconds) gives the rate that covers
 * about two thirds of the distance in that time.
 */

/* ======================== Sizes and settings ======================== */

#define BANDS              768
#define BANDS_PER_OCTAVE   72.0f
#define BANDS_PER_SEMITONE 6
#define LOWEST_HZ          13.75f   /* band 0: an A, so that bands line up with the notes */
#define HOP                256      /* samples between analysis steps */
#define HISTORY_LINES      512      /* lines of history remembered */
#define MAX_PEAKS          32       /* peaks followed at once */
#define SEMITONES          128
#define NOTE_MEMORY        512      /* note steps remembered: about 41 s */
#define NOTE_CONTEXT       10       /* note steps compared when looking for a repeat */
#define STEPS_PER_NOTE     15       /* analysis steps in one note step */
#define MAX_INPUT          8192     /* samples in one th_feed() */
#define MAX_WIDTH          1600
#define MAX_HEIGHT         1200
#define BANDS_PER_REGION   64       /* gain is controlled region by region */
#define REGIONS            13

#define LN2 .69314718056

/* What th_render() should draw. Add together the ones you want. */
enum {
  TH_PEAKS    = 1,     /* white marks and trails on the peaks */
  TH_HISTORY  = 2,     /* the last few seconds, flowing down the lower half */
  TH_HARMONY  = 4,     /* brackets and bars between notes that harmonise */
  TH_GLOW     = 8,     /* coloured light above the hills */
  TH_PULSES   = 16,    /* flashes at the sides on beats: bass left, treble right */
  TH_STEREO   = 32,    /* colour by side: at first magenta is left, cyan is right */
  TH_EXPECTED = 64,    /* the notes likely to come next, along the top */
  TH_NEWNESS  = 128,   /* white tips on sound that has just begun */
  TH_ALL      = 255
};

/* TH_API(name) makes a function visible to JavaScript. In plain C it does nothing. */
#ifdef __wasm__
#define TH_API(name) __attribute__((export_name(#name), visibility("default")))
#else
#define TH_API(name)
#endif

typedef unsigned char u8;
typedef unsigned int u32;

/* Eight floats handled at once. `aligned` and `may_alias` tell the compiler that
 * these are read from, and written to, ordinary arrays of floats. */
typedef float float8 __attribute__((vector_size(32), aligned(4), may_alias));

/* ======================== State ======================== */

/* A peak being followed from step to step. An empty slot has a strength of 0. */
typedef struct {
  float position;       /* in bands, with a fraction; smoothed */
  float strength;       /* height, 0 to 1; smoothed */
  int age;              /* steps in which it has been seen */
  int missed;           /* steps in a row in which it has not */
  int harmonising;      /* 1 while joined to another note */
  float last_position;  /* where it was last seen, unsmoothed */
  float last_move;      /* how far it had moved by then */
  float clearness;      /* how far it stands above its surroundings, 0 to 1 */
  float jerkiness;      /* how unevenly it moves: noise jumps about, notes glide */
  int is_note;          /* 1 once it has shown itself to be a real note, not noise */
  float home;           /* where it has been lately */
  float wander;         /* how far it strays from there */
} Peak;

/* What one line of history remembers about one band, packed small. */
enum { LINE_HEIGHT, LINE_PEAK, LINE_SIDE, LINE_HARMONY, LINE_VALUES };

/* Which resonator values are which, in th.resonators. Each band has two in a row:
 * the second listens to the first, which makes it better at ignoring other pitches. */
enum { FIRST_REAL, FIRST_IMAG, SECOND_REAL, SECOND_IMAG, RESONATOR_VALUES };

static struct {
  /* --- The resonators --- */
  float turn_real[BANDS], turn_imag[BANDS];      /* how each turns and fades in one sample */
  float input_gain[BANDS];                       /* 0 for bands too high for this sample rate */
  float resonators[2][RESONATOR_VALUES][BANDS];  /* by ear */
  float weight[BANDS];                           /* loudness correction, to match hearing */
  float energy_rate[BANDS];                      /* how fast the measured energy may change */
  float band_hz[BANDS];
  int steps_to_trust[BANDS];                     /* steps a peak must last to count as a note */
  float input[2][MAX_INPUT];                     /* by ear */

  /* --- Results for each band --- */
  float energy[2][BANDS];                        /* by ear, smoothed */
  float loudness[BANDS], last_loudness[BANDS];   /* both ears, weighted to match hearing */
  float height[BANDS];                           /* after gain control, 0 to 1 */
  float settled[BANDS];                          /* the part of the height you are now used to */
  float side[BANDS];                             /* -1 left, 0 middle, 1 right */
  float harmony[BANDS];                          /* 1 between two notes that harmonise */

  /* --- Gain control: how loud the sound has been lately --- */
  float region_level[REGIONS];
  float overall_level;
  float long_level;                              /* much slower, for the whole piece */

  /* --- Beats: 0 to 1, and the strongest lately, to measure them against --- */
  float bass_pulse, treble_pulse, bass_strongest, treble_strongest;

  Peak peaks[MAX_PEAKS];

  /* --- Memory of notes, used to expect the next ones --- */
  float notes[NOTE_MEMORY][SEMITONES];           /* a ring: the newest replaces the oldest */
  float notes_energy[NOTE_MEMORY];
  float expected[SEMITONES];
  float usual_notes[SEMITONES];                  /* those this piece keeps using */
  int note_steps;                                /* how many there have been */

  int step_count;
  int samples_waiting;                           /* samples heard since the last step */
  int stereo_countdown;                          /* above 0 while the ears need separate work */
  float likeness[NOTE_CONTEXT][NOTE_MEMORY];     /* each recent note step against earlier ones */
  u32 line_count;
  float sample_rate, step_seconds;

  /* --- History, a ring of lines --- */
  u8 lines[HISTORY_LINES][BANDS][LINE_VALUES];
  u8 line_pulses[HISTORY_LINES][2];              /* bass, treble */
  u32 line_pixels[HISTORY_LINES][MAX_WIDTH];     /* the same lines as colours */
  int line_pixels_for[HISTORY_LINES];            /* the features they show, or -1 if out of date */
  float last_view[5];                            /* the size and range they were made for */

  /* --- Drawing: worked out once for each column, left to right --- */
  int column_band[MAX_WIDTH];                    /* the band just below its pitch... */
  int column_blend[MAX_WIDTH];                   /* ...and how far it is to the next, 0 to 256 */
  float column_height[MAX_WIDTH];                /* of the hill, in pixels */
  float column_settled[MAX_WIDTH];               /* height at which the white tip starts */
  float column_side[MAX_WIDTH];
  float column_harmony[MAX_WIDTH];
  float column_peak[MAX_WIDTH];                  /* peak marks; above 1 if it harmonises */
  float column_expected[MAX_WIDTH];
  float column_softness[MAX_WIDTH];              /* 1 on the flat, less on steep slopes */
  float column_plain_top[MAX_WIDTH];             /* below this height it is one plain colour */
  u32 column_colour[MAX_WIDTH];                  /* ...which is this */
  u32 band_colours[BANDS+1];
  u32 column_glow[MAX_WIDTH];

  /* Keep this last: th_init() clears everything before it. */
  u32 pixels[MAX_WIDTH*MAX_HEIGHT];
} th;

/* ======================== A little maths, so that no C library is needed ======================== */

#ifdef __wasm__
/* The compiler may call this by itself. `volatile` stops it from turning the loop into a call to memset. */
void *memset(void *start, int value, unsigned long size){
  volatile u8 *p=start;
  while(size--) *p++=(u8)value;
  return start;
}
#endif

static float square_root(float x){ return __builtin_sqrtf(x); }
static float smaller(float a, float b){ return a<b ? a : b; }
static float larger(float a, float b){ return a>b ? a : b; }
static float magnitude(float x){ return x<0 ? -x : x; }
static float limit_0_to_1(float x){ return smaller(larger(x,0),1); }

/* e to the power x. Halves x until it is small, adds up the usual series, then squares the answer back up. */
static double exponential(double x){
  double term=1, sum=1;
  int halvings=0;
  while(x>.5 || x<-.5){ x*=.5; halvings++; }
  for(int i=1; i<12; i++){ term*=x/i; sum+=term; }
  while(halvings--) sum*=sum;
  return sum;
}

/* The sine and cosine of an angle from 0 to pi, by the usual series. */
static void sine_and_cosine(double angle, double *sine, double *cosine){
  double cosine_term=1, sine_term=angle, squared=angle*angle;
  *sine=angle;
  *cosine=1;
  for(int i=1; i<14; i++){
    cosine_term*=-squared/((2*i-1)*(2*i));
    *cosine+=cosine_term;
    sine_term*=-squared/((2*i)*(2*i+1));
    *sine+=sine_term;
  }
}

/* A quick log to base 2, for x above 0. A float is stored as 2^exponent * (1 to 2): the exponent is
 * read straight from its bits, and a curve fitted to log2 deals with the rest. */
static float log_base_2(float x){
  union { float number; u32 bits; } parts={x};
  float exponent=(float)((int)(parts.bits>>23)-127);
  parts.bits=(parts.bits&0x7fffff)|0x3f800000;
  float m=parts.number;
  return exponent+(-2.153620f+m*(3.047884f+m*(-1.051875f+m*.158248f)));
}

static float power(float x, float exponent){
  return (float)exponential(.6931472*exponent*log_base_2(larger(x,1e-12f)));
}

/* How far to glide in one step, to cover about two thirds of the distance in this many seconds. */
static float glide_rate(float seconds){
  return 1-(float)exponential(-th.step_seconds/seconds);
}

/* ======================== Reading the results ======================== */

/* Where to write the samples for an ear: 0 left, 1 right. Room for MAX_INPUT of them. */
TH_API(th_input) float *th_input(int ear){ return th.input[ear&1]; }

/* The picture last drawn: width * height pixels, row by row from the top left, as bytes R, G, B, A. */
TH_API(th_pixels) u32 *th_pixels(void){ return th.pixels; }

/* BANDS heights, 0 to 1. Band b is at 13.75 * 2^(b/72) Hz. */
TH_API(th_heights) float *th_heights(void){ return th.height; }

/* BANDS sides: -1 left, 0 middle, 1 right. */
TH_API(th_sides) float *th_sides(void){ return th.side; }

/* SEMITONES strengths: the notes heard at the latest note step. Semitone s is at 13.75 * 2^(s/12) Hz. */
TH_API(th_notes) float *th_notes(void){ return th.notes[(th.note_steps+NOTE_MEMORY-1)%NOTE_MEMORY]; }

/* SEMITONES strengths: the notes expected in the next half second or so. */
TH_API(th_expected_notes) float *th_expected_notes(void){ return th.expected; }

/* How many note steps there have been: when it goes up, th_notes() is new. */
TH_API(th_note_steps) int th_note_steps(void){ return th.note_steps; }

/* How strong the beat is now, 0 to 1. Pass 0 for bass, 1 for treble. */
TH_API(th_pulse) float th_pulse(int treble){ return treble ? th.treble_pulse : th.bass_pulse; }

/* How many notes are harmonising with another. */
TH_API(th_harmony_count) int th_harmony_count(void){
  int count=0;
  for(int i=0; i<MAX_PEAKS; i++) count+=th.peaks[i].harmonising;
  return count;
}

/* ======================== Matching hearing ======================== */

/* How many more decibels each pitch needs to sound as loud as 1,000 Hz, at the level of
 * talking: the 60 phon curve of ISO 226:2003. The two end rows lie outside the standard;
 * they only carry on the trend, as hearing falls away fast at both ends. */
static const float HEARING_CURVE[][2]={   /* Hz, decibels */
  {10, 68},
  {20, 49.5f},   {25, 44.2f},   {31.5f, 39.1f}, {40, 34.2f},    {50, 30.0f},
  {63, 25.9f},   {80, 22.1f},   {100, 18.7f},   {125, 15.6f},   {160, 12.5f},
  {200, 9.9f},   {250, 7.5f},   {315, 5.4f},    {400, 3.5f},    {500, 2.1f},
  {630, 0.8f},   {800, -0.1f},  {1000, 0.0f},   {1250, 2.2f},   {1600, 3.2f},
  {2000, -0.0f}, {2500, -2.7f}, {3150, -3.6f},  {4000, -2.4f},  {5000, 0.9f},
  {6300, 6.4f},  {8000, 11.7f}, {10000, 13.2f}, {12500, 8.6f},
  {24000, 60}
};

/* 0 ignores the curve, 1 follows it fully. Not part of `th`, so that th_init() leaves it alone. */
static float hearing_match=.4f;

/* Work out th.weight from the curve. */
static void set_weights(void){
  int row=0;
  for(int band=0; band<BANDS; band++){
    float hz=th.band_hz[band];
    while(hz>HEARING_CURVE[row+1][0]) row++;
    const float *below=HEARING_CURVE[row], *above=HEARING_CURVE[row+1];

    /* draw a straight line between the two rows, by pitch rather than by Hz */
    float between=log_base_2(hz/below[0])/log_base_2(above[0]/below[0]);
    float decibels=below[1]+between*(above[1]-below[1]);

    /* .115129255 is ln(10)/20, which turns decibels into a power of e */
    th.weight[band]=th.input_gain[band]>0 ? 2*(float)exponential(-.115129255*hearing_match*decibels) : 0;
  }
}

/* The region whose centre is nearest to a band. */
static int nearest_region(int band){ return (band+BANDS_PER_REGION/2)/BANDS_PER_REGION; }

/* The loudness that counts as loud near a band: partly from the whole sound, partly from its own
 * surroundings, so that a quiet melody still shows beside a loud bass. */
static float local_level(int band){
  float place=band/(float)BANDS_PER_REGION;
  int region=(int)place;
  float between=place-region;
  float nearby=th.region_level[region]*(1-between)+th.region_level[region+1]*between;
  return larger(.55f*th.overall_level+.45f*larger(nearby,.08f*th.overall_level),.002f);
}

/* Choose how closely the picture matches hearing: 0 not at all, 1 fully. It starts at 0.4.
 * What is on show is changed to suit, so it works while paused too. */
TH_API(th_set_hearing_match) void th_set_hearing_match(float amount){
  hearing_match=limit_0_to_1(amount);
  if(!(th.sample_rate>0)) return;      /* th_init() has not been called yet, and will do the rest */

  float old_weight[BANDS], old_level[BANDS];
  for(int band=0; band<BANDS; band++){
    old_weight[band]=th.weight[band];
    old_level[band]=local_level(band);
  }
  set_weights();

  /* reweigh the loudness of each band, noting the loudest before and after: overall, and by region */
  float region_before[REGIONS]={0}, region_after[REGIONS]={0};
  float loudest_before=1e-9f, loudest_after=1e-9f;
  for(int band=0; band<BANDS; band++) if(old_weight[band]>0){
    int region=nearest_region(band);
    float change=th.weight[band]/old_weight[band];
    region_before[region]=larger(region_before[region],th.loudness[band]);
    loudest_before=larger(loudest_before,th.loudness[band]);
    th.loudness[band]*=change;
    th.last_loudness[band]*=change;
    region_after[region]=larger(region_after[region],th.loudness[band]);
    loudest_after=larger(loudest_after,th.loudness[band]);
  }

  /* move the gain control to where it would have settled */
  float overall_change=loudest_after/loudest_before;
  float long_gain_change=power(overall_change,-.33f);      /* see long_gain in update_gain() */
  th.overall_level*=overall_change;
  th.long_level*=overall_change;
  for(int region=0; region<REGIONS; region++)
    if(region_before[region]>1e-9f) th.region_level[region]*=region_after[region]/region_before[region];

  /* undo the soft limit of update_heights(), apply the changes, and limit again */
  for(int band=0; band<BANDS; band++) if(old_weight[band]>0){
    float limited=smaller(th.height[band],.999f);
    float unlimited=limited/square_root(1-limited*limited)*long_gain_change
                    *th.weight[band]/old_weight[band]*square_root(old_level[band]/local_level(band));
    float height=unlimited/square_root(1+unlimited*unlimited);
    th.settled[band]*=height/larger(limited,1e-6f);
    th.height[band]=height;
  }
  for(int i=0; i<MAX_PEAKS; i++){
    Peak *peak=&th.peaks[i];
    if(peak->strength>0) peak->strength=th.height[(int)peak->position];
  }
}

/* ======================== Starting ======================== */

/* Start, or start afresh. Call it before feeding sound, and again if the sample rate changes.
 * The settings made with th_set_hearing_match() and th_set_hue() are kept. */
TH_API(th_init) void th_init(float sample_rate){
  __builtin_memset(&th,0,(unsigned long)((char*)th.pixels-(char*)&th));
  th.sample_rate=sample_rate;
  th.step_seconds=HOP/sample_rate;

  for(int band=0; band<BANDS; band++){
    float hz=LOWEST_HZ*(float)exponential(LN2*band/BANDS_PER_OCTAVE);
    th.band_hz[band]=hz;
    if(hz>sample_rate*.48f) continue;      /* too high for this sample rate, so it stays silent */

    /* The range each band hears, in Hz. As in the ear, it grows with pitch in the bass and levels off higher up. */
    float width=.1f*hz/(1+hz/700)+.008f*hz+1.2f;

    /* Narrow bands respond slowly, so their peaks must last longer before they are trusted. */
    th.steps_to_trust[band]=(int)larger(16,400/width);

    /* A resonator is a point going round a circle at its own pitch, and shrinking a little each sample.
     * Each new sample nudges it. Nudges in time with it add up; others cancel out. */
    double shrink=exponential(-3.14159265*width/sample_rate);
    double angle=6.283185307179586*hz/sample_rate;
    double sine, cosine;
    sine_and_cosine(angle,&sine,&cosine);
    th.turn_real[band]=(float)(shrink*cosine);
    th.turn_imag[band]=(float)(shrink*sine);
    th.input_gain[band]=(float)(1-shrink);

    th.energy_rate[band]=1-(float)exponential(-th.step_seconds/larger(.7f/hz,.003f));
  }
  set_weights();

  /* start by expecting fairly quiet sound */
  th.overall_level=.01f;
  th.long_level=.03f;
  th.bass_strongest=th.treble_strongest=.02f;
  for(int region=0; region<REGIONS; region++) th.region_level[region]=.01f;
}

/* ======================== Listening ======================== */

/* Pass `count` samples, starting at `first`, through the resonators of the first `ears` ears.
 * This is the busiest part of the engine, so it handles eight bands at a time. */
static void run_resonators(int first, int count, int ears){
  for(int ear=0; ear<ears; ear++){
    const float *samples=th.input[ear]+first;
    float (*state)[BANDS]=th.resonators[ear];

    for(int band=0; band<BANDS; band+=8){
      if(!(th.input_gain[band]>0)) break;      /* this band and all above it are too high */

      float8 turn_real=*(float8*)(th.turn_real+band);
      float8 turn_imag=*(float8*)(th.turn_imag+band);
      float8 gain=*(float8*)(th.input_gain+band);
      float8 real1=*(float8*)(state[FIRST_REAL]+band),  imag1=*(float8*)(state[FIRST_IMAG]+band);
      float8 real2=*(float8*)(state[SECOND_REAL]+band), imag2=*(float8*)(state[SECOND_IMAG]+band);
      float8 turned;

      for(int i=0; i<count; i++){
        /* Turn and shrink each point, then add what is new: the sample for the first resonator, and the
         * first resonator for the second. The tiny offset stops silence from fading into
         * extremely small numbers, which some processors handle very slowly. */
        turned=real1*turn_real-imag1*turn_imag+gain*(samples[i]+1e-10f);
        imag1=real1*turn_imag+imag1*turn_real;
        real1=turned;

        turned=real2*turn_real-imag2*turn_imag+gain*real1;
        imag2=real2*turn_imag+imag2*turn_real+gain*imag1;
        real2=turned;
      }

      *(float8*)(state[FIRST_REAL]+band)=real1;
      *(float8*)(state[FIRST_IMAG]+band)=imag1;
      *(float8*)(state[SECOND_REAL]+band)=real2;
      *(float8*)(state[SECOND_IMAG]+band)=imag2;
    }
  }
}

/* How loud each band is now, from how far its resonator swings. */
static void measure_loudness(void){
  for(int band=0; band<BANDS; band++){
    float left_real=th.resonators[0][SECOND_REAL][band], left_imag=th.resonators[0][SECOND_IMAG][band];
    float right_real=th.resonators[1][SECOND_REAL][band], right_imag=th.resonators[1][SECOND_IMAG][band];
    float rate=th.energy_rate[band];
    th.energy[0][band]+=rate*(left_real*left_real+left_imag*left_imag-th.energy[0][band]);
    th.energy[1][band]+=rate*(right_real*right_real+right_imag*right_imag-th.energy[1][band]);
    th.loudness[band]=th.weight[band]*square_root(.5f*(th.energy[0][band]+th.energy[1][band])+1e-20f);
  }
}

/* Gain control, so that quiet and loud sound both fill the picture. It keeps track of how loud things have been
 * overall, in each region, and very slowly for the whole piece. Returns the gain for the whole piece. */
static float update_gain(void){
  float loudest_in[REGIONS]={0}, loudest=0;
  for(int band=0; band<BANDS; band++){
    int region=nearest_region(band);
    loudest_in[region]=larger(loudest_in[region],th.loudness[band]);
    loudest=larger(loudest,th.loudness[band]);
  }

  /* quick to notice loud sound, slow to forget it */
  float rise=glide_rate(.03f), fall=glide_rate(2.5f);
  th.overall_level+=(loudest>th.overall_level ? rise : fall)*(loudest-th.overall_level);
  for(int region=0; region<REGIONS; region++){
    float now=loudest_in[region];
    th.region_level[region]+=(now>th.region_level[region] ? rise : fall)*(now-th.region_level[region]);
  }

  /* pauses don't count towards the level of the whole piece */
  if(loudest>.0015f) th.long_level+=glide_rate(loudest>th.long_level ? 3.f : 12.f)*(loudest-th.long_level);
  float long_gain=1.15f*power(larger(th.long_level,.003f),-.33f);
  return long_gain;
}

/* Turn loudness into the heights of the hills, and work out newness, side and beats. */
static void update_heights(float long_gain){
  float fall=glide_rate(.09f), rise=glide_rate(.007f), settle=glide_rate(.35f), lean=glide_rate(.06f);
  float bass_rise=0, treble_rise=0;

  for(int band=0; band<BANDS; band++){
    float height=long_gain*th.loudness[band]/square_root(local_level(band));
    height=height/square_root(1+height*height);      /* a soft limit: never quite reaches 1 */

    /* beats show up as many bands getting louder at once */
    float louder_by=th.loudness[band]-th.last_loudness[band];
    th.last_loudness[band]=th.loudness[band];
    if(louder_by>0){
      if(th.band_hz[band]<180) bass_rise+=louder_by;
      else if(th.band_hz[band]>1800) treble_rise+=louder_by;
    }

    th.height[band]+=(height>th.height[band] ? rise : fall)*(height-th.height[band]);

    /* the listener gets used to a lasting sound; whatever stands above that is new */
    th.settled[band]+=settle*(th.height[band]-th.settled[band]);
    th.settled[band]=smaller(th.settled[band],th.height[band]);

    float left=square_root(th.energy[0][band]), right=square_root(th.energy[1][band]);
    float side=(right-left)/(right+left+1e-5f);
    th.side[band]+=lean*(side-th.side[band]);
  }

  /* a pulse is a rise of over 40% of the strongest lately; it then fades by itself */
  float forget=glide_rate(4.f);
  th.bass_strongest=larger(bass_rise,th.bass_strongest-forget*(th.bass_strongest-.02f));
  th.treble_strongest=larger(treble_rise,th.treble_strongest-forget*(th.treble_strongest-.02f));
  th.bass_pulse=larger(th.bass_pulse*.9f,limit_0_to_1((bass_rise/th.bass_strongest-.4f)*1.9f));
  th.treble_pulse=larger(th.treble_pulse*.86f,limit_0_to_1((treble_rise/th.treble_strongest-.4f)*1.9f));
}

/* ======================== Peaks ======================== */

/* Match a peak seen at `position` to the nearest one being followed, or start following it.
 * `seen` marks the slots already used in this step. */
static void follow_peak(float position, float height, float dip, int *seen){
  int nearest=-1, weakest=-1;
  float nearest_distance=4.5f, weakest_strength=9;      /* a peak moves less than 4.5 bands in a step */
  for(int i=0; i<MAX_PEAKS; i++){
    if(seen[i]) continue;
    if(th.peaks[i].strength>0){
      float distance=magnitude(th.peaks[i].position-position);
      if(distance<nearest_distance){ nearest_distance=distance; nearest=i; }
    }
    if(th.peaks[i].strength<weakest_strength){ weakest_strength=th.peaks[i].strength; weakest=i; }
  }

  if(nearest>=0){
    Peak *peak=&th.peaks[nearest];
    float move=position-peak->last_position;
    peak->jerkiness+=.06f*(magnitude(move-peak->last_move)-peak->jerkiness);
    peak->clearness+=.06f*((height-dip)/height-peak->clearness);
    peak->last_position=position;
    peak->last_move=move;
    peak->home+=.03f*(position-peak->home);
    peak->wander+=.03f*(magnitude(position-peak->home)-peak->wander);
    peak->position+=.45f*(position-peak->position);
    peak->strength+=.4f*(height-peak->strength);
    peak->age++;
    peak->missed=0;
    seen[nearest]=1;
  } else if(weakest>=0 && weakest_strength<height){
    /* an empty slot, or else the weakest peak if this one is stronger */
    th.peaks[weakest]=(Peak){
      .position=position, .strength=height, .age=1,
      .last_position=position, .jerkiness=1, .home=position
    };
    seen[weakest]=1;
  }
}

/* Find the peaks of the hills, and follow them from step to step. */
static void update_peaks(void){
  const float *height=th.height;
  int seen[MAX_PEAKS]={0};

  for(int band=4; band<BANDS-4; band++){
    float top=height[band];
    if(top<.045f) continue;
    if(top<height[band-1] || top<=height[band+1] || top<height[band-3] || top<height[band+3]) continue;

    /* Go down each side until the ground rises above this peak, noting the lowest point. The higher of
     * the two is the dip: as with a mountain, it is how far you must go down to reach higher ground. */
    float left_low=top, right_low=top;
    for(int b=band-1; b>=0 && b>band-50 && height[b]<=top; b--) left_low=smaller(left_low,height[b]);
    for(int b=band+1; b<BANDS && b<band+50 && height[b]<=top; b++) right_low=smaller(right_low,height[b]);
    float dip=larger(left_low,right_low);
    if(top-dip<larger(.015f,.13f*top)) continue;      /* only a bump on a bigger hill */

    /* the true top lies between bands: fit a parabola through three points to find it */
    float before=height[band-1], after=height[band+1];
    float position=band+.5f*(before-after)/(before-2*top+after-1e-9f);

    follow_peak(position,top,dip,seen);
  }

  /* fade the peaks that were not seen, and drop them after a few steps */
  for(int i=0; i<MAX_PEAKS; i++) if(!seen[i] && th.peaks[i].strength>0){
    th.peaks[i].strength*=.86f;
    if(++th.peaks[i].missed>8) th.peaks[i]=(Peak){0};
  }
}

/* ======================== Harmony ======================== */

/* Is this peak a real note?
 *
 * Noise is full of passing bumps, and some always happen to be a third or a fifth apart. But they are shallow and
 * jump about, while notes stand clear and move smoothly, even with vibrato. So a peak has to earn its place, and
 * keeps it until it is clearly gone. Bass resonators are slow, so noise changes slowly there too, and looks more like
 * a note: low peaks have to last longer, about 0.3 s at 50 Hz. Tuned with a recording made on a train. */
static int looks_like_a_note(const Peak *peak){
  float score=peak->clearness-.6f*peak->jerkiness-.05f*peak->wander;
  float score_needed=peak->is_note ? .1f : .2f;
  return peak->age>=th.steps_to_trust[(int)peak->position] && score>score_needed;
}

/* Do two notes this many semitones apart sound smooth together? */
static int is_consonant(float semitones){
  /* minor third, major third, fourth, fifth, minor sixth, major sixth, octave */
  static const float SMOOTH[]={3,4,5,7,8,9,12};
  int found=0;
  for(int i=0; i<7; i++) if(magnitude(semitones-SMOOTH[i])<.32f) found=1;
  return found;
}

/* Join each note to the nearest one above that harmonises with it. */
static void update_harmony(void){
  /* list the real notes, lowest first */
  Peak *notes[MAX_PEAKS];
  int note_count=0;
  for(int i=0; i<MAX_PEAKS; i++){
    Peak *peak=&th.peaks[i];
    peak->harmonising=0;
    peak->is_note=looks_like_a_note(peak);
    if(!peak->is_note || !(peak->strength>.075f)) continue;
    int place=note_count++;
    while(place>0 && notes[place-1]->position>peak->position){ notes[place]=notes[place-1]; place--; }
    notes[place]=peak;
  }

  float target[BANDS]={0};      /* 1 for the bands between two joined notes */
  for(int i=0; i<note_count; i++) for(int j=i+1; j<note_count; j++){
    Peak *low=notes[i], *high=notes[j];
    float semitones=(high->position-low->position)/BANDS_PER_SEMITONE;
    if(semitones>12.4f) break;
    if(!is_consonant(semitones)) continue;
    low->harmonising=high->harmonising=1;
    for(int band=(int)(low->position+.5f); band<=(int)(high->position+.5f); band++) target[band]=1;
    break;
  }

  float rate=glide_rate(.025f);
  for(int band=0; band<BANDS; band++){
    th.harmony[band]+=rate*(target[band]-th.harmony[band]);
    if(th.harmony[band]<1e-6f) th.harmony[band]=0;
  }
}

/* ======================== Expecting the next notes ======================== */

/* A place in the ring of note memory. `step` may be as low as -2*NOTE_MEMORY. */
static int note_slot(int step){ return (step+2*NOTE_MEMORY)%NOTE_MEMORY; }

/* Look for earlier moments like the last 0.8 s, and expect what came after them. */
static void update_expected(void){
  int now=note_slot(th.note_steps%NOTE_MEMORY);
  float *current=th.notes[now], current_energy=0;

  /* remember the notes sounding now */
  for(int s=0; s<SEMITONES; s++) current[s]=0;
  for(int i=0; i<MAX_PEAKS; i++) if(th.peaks[i].age>8 && th.peaks[i].strength>.06f){
    int semitone=(int)(th.peaks[i].position/BANDS_PER_SEMITONE+.5f);
    if(semitone<SEMITONES) current[semitone]=larger(current[semitone],th.peaks[i].strength);
  }
  for(int s=0; s<SEMITONES; s++) current_energy+=current[s]*current[s];
  th.notes_energy[now]=current_energy;

  /* Compare them with each earlier note step, `lag` steps ago. The answers are kept, as the
   * search below needs those of the last NOTE_CONTEXT steps. Nearer than 8 is too recent to be a repeat. */
  int context_now=th.note_steps%NOTE_CONTEXT;
  int remembered=th.note_steps<NOTE_MEMORY ? th.note_steps : NOTE_MEMORY-1;
  th.note_steps++;
  for(int lag=8; lag<=remembered; lag++){
    float *earlier=th.notes[note_slot(now-lag)], total=0;
    if(current_energy>0) for(int s=0; s<SEMITONES; s++) total+=current[s]*earlier[s];
    th.likeness[context_now][lag]=total;
  }

  if(current_energy<=0){      /* silence: let the expected notes fade */
    for(int s=0; s<SEMITONES; s++) th.expected[s]*=.8f;
    return;
  }

  for(int s=0; s<SEMITONES; s++) th.usual_notes[s]+=.006f*(current[s]-th.usual_notes[s]);

  /* How like the last NOTE_CONTEXT steps was each earlier stretch? 1 means the same notes in the same
   * proportions. Later steps count for more. */
  static float match[NOTE_MEMORY];
  float best_match=0;
  int usable=th.note_steps<NOTE_MEMORY-8 ? th.note_steps : NOTE_MEMORY-8;
  for(int lag=8; lag<usable-NOTE_CONTEXT; lag++){
    float alike=0, energy_now=1e-6f, energy_then=1e-6f;
    for(int back=0; back<NOTE_CONTEXT; back++){
      float weight=1-.07f*back;
      alike+=weight*th.likeness[(context_now-back+NOTE_CONTEXT)%NOTE_CONTEXT][lag];
      energy_now+=weight*th.notes_energy[note_slot(now-back)];
      energy_then+=weight*th.notes_energy[note_slot(now-back-lag)];
    }
    match[lag]=alike/square_root(energy_now*energy_then);
    best_match=larger(best_match,match[lag]);
  }

  /* add up what followed the best matches, 4 to 6 note steps later (0.3 to 0.5 s) */
  float followed[SEMITONES]={0}, total_weight=0;
  for(int lag=8; lag<usable-NOTE_CONTEXT; lag++){
    float weight=match[lag]/(best_match+1e-6f);
    if(weight<.75f) continue;
    weight*=weight; weight*=weight; weight*=weight; weight*=weight;      /* to the power 16: favours the very best */
    total_weight+=weight;
    for(int ahead=4; ahead<=6; ahead++){
      float *then=th.notes[note_slot(now-lag+ahead)];
      for(int s=0; s<SEMITONES; s++) followed[s]+=weight*then[s];
    }
  }

  /* Mix three guesses: the notes this piece keeps using, what followed before, and what is sounding now.
   * Each is first scaled to the same size, then given its share. */
  float usual_share=1e-6f, followed_share=1e-6f, current_share=0;
  for(int s=0; s<SEMITONES; s++){
    usual_share+=th.usual_notes[s]*th.usual_notes[s];
    followed_share+=followed[s]*followed[s];
    current_share+=current[s]*current[s];
  }
  usual_share=.45f/square_root(usual_share);
  followed_share=total_weight>0 ? (.35f+.65f*best_match)/square_root(followed_share) : 0;
  current_share=.3f/square_root(current_share+1e-6f);
  for(int s=0; s<SEMITONES; s++){
    float guess=usual_share*th.usual_notes[s]+followed_share*followed[s]+current_share*current[s];
    th.expected[s]+=.6f*(.8f*guess-th.expected[s]);
  }
}

/* ======================== One step of analysis ======================== */

/* How strongly to draw a peak: it fades in over its first few steps. */
static float peak_brightness(const Peak *peak, float boost){
  return limit_0_to_1(peak->strength*boost)*limit_0_to_1((peak->age-5)/8.f);
}

/* Save the present moment as a line of history. */
static void remember_line(void){
  u32 slot=th.line_count++%HISTORY_LINES;
  u8 (*line)[LINE_VALUES]=th.lines[slot];

  for(int band=0; band<BANDS; band++){
    line[band][LINE_HEIGHT]=(u8)(255*limit_0_to_1(th.height[band]));
    line[band][LINE_PEAK]=0;
    line[band][LINE_SIDE]=(u8)(127.5f+127*th.side[band]);
    line[band][LINE_HARMONY]=(u8)(255*th.harmony[band]);
  }

  /* mark each peak on the few bands around it */
  for(int i=0; i<MAX_PEAKS; i++) if(th.peaks[i].age>5){
    const Peak *peak=&th.peaks[i];
    float brightness=peak_brightness(peak,2.2f);
    int middle=(int)peak->position;
    for(int band=middle-2; band<=middle+3; band++) if(band>=0 && band<BANDS){
      float distance=magnitude(band-peak->position);
      float mark=255*brightness*limit_0_to_1(1.7f-distance);
      if(mark>line[band][LINE_PEAK]) line[band][LINE_PEAK]=(u8)mark;
    }
  }

  th.line_pixels_for[slot]=-1;
  th.line_pulses[slot][0]=(u8)(255*th.bass_pulse);
  th.line_pulses[slot][1]=(u8)(255*th.treble_pulse);
}

/* Everything that happens each HOP samples. */
static void analyse_step(void){
  measure_loudness();
  float long_gain=update_gain();
  update_heights(long_gain);
  update_peaks();
  update_harmony();
  if(th.step_count%STEPS_PER_NOTE==0) update_expected();
  if(th.step_count++&1) remember_line();      /* every second step */
}

/* Listen to the first `count` samples now in th_input(0) and th_input(1), up to MAX_INPUT. */
TH_API(th_feed) void th_feed(int count){
  if(!(th.sample_rate>0)) return;      /* th_init() has not been called yet */
  if(count>MAX_INPUT) count=MAX_INPUT;

  int done=0;
  while(done<count){
    int part=HOP-th.samples_waiting;      /* as far as the next analysis step */
    if(part>count-done) part=count-done;

    /* A microphone is usually mono. Once both ears have matched for a second, one is worked out and copied. */
    int same=1;
    for(int i=done; i<done+part; i++) same&=th.input[0][i]==th.input[1][i];
    if(!same) th.stereo_countdown=(int)th.sample_rate;
    else th.stereo_countdown=th.stereo_countdown>part ? th.stereo_countdown-part : 0;

    if(th.stereo_countdown) run_resonators(done,part,2);
    else {
      run_resonators(done,part,1);
      __builtin_memcpy(th.resonators[1],th.resonators[0],sizeof th.resonators[0]);
    }

    done+=part;
    th.samples_waiting+=part;
    if(th.samples_waiting==HOP){ th.samples_waiting=0; analyse_step(); }
  }
}

/* ======================== Colours ======================== */

/* A pixel is one u32. In memory its bytes run R, G, B, A, so on a little-endian machine red is the lowest byte. */
#define OPAQUE       0xff000000u
#define NEARLY_BLACK 0xff0c0403u      /* red 3, green 4, blue 12: the background */

static inline u32 pixel(float r, float g, float b){
  return OPAQUE|(u32)smaller(b,255)<<16|(u32)smaller(g,255)<<8|(u32)smaller(r,255);
}
static inline float red_of(u32 p){ return p&255; }
static inline float green_of(u32 p){ return p>>8&255; }
static inline float blue_of(u32 p){ return p>>16&255; }

/* Mix two pixels, with weights out of 256. Red and blue have a spare byte between them, so one
 * multiplication does both; green goes by itself. */
static inline u32 mix_pixels(u32 a, u32 b, u32 weight_a, u32 weight_b){
  u32 red_blue=(((a&0xff00ff)*weight_a+(b&0xff00ff)*weight_b)>>8)&0xff00ff;
  u32 green=(((a&0xff00)*weight_a+(b&0xff00)*weight_b)>>8)&0xff00;
  return OPAQUE|red_blue|green;
}

enum { HILLS, GLOW, TRAILS, LAYERS };            /* what is being coloured */
enum { MIDDLE, LEFT, RIGHT, PLACES };            /* where the sound comes from */

static const float ORIGINAL_COLOURS[LAYERS][PLACES][3]={
  /*             middle          left            right     */
  [HILLS]  ={ {28, 58, 255}, {243, 58, 255}, {28, 223, 255} },
  [GLOW]   ={ {20, 34, 243}, {250, 34, 243}, {20, 230, 243} },
  [TRAILS] ={ {20, 40, 238}, {245, 40, 238}, {20, 225, 238} }
};

/* The colours in use, after th_set_hue(). Not part of `th`, so that th_init() leaves them alone. */
static float colours[LAYERS][PLACES][3];
static int colours_ready;

/* Colour every line of history again when it is next drawn. */
static void forget_line_pixels(void){
  for(int slot=0; slot<HISTORY_LINES; slot++) th.line_pixels_for[slot]=-1;
}

/* Turn one colour round the colour wheel. */
static void turn_colour(const float *from, float *to, float degrees, float most_light){
  float r=from[0], g=from[1], b=from[2];
  if(degrees==0){ to[0]=r; to[1]=g; to[2]=b; return; }

  /* the wheel has six parts: red at 0, green at 2, blue at 4 */
  float highest=larger(r,larger(g,b)), lowest=smaller(r,smaller(g,b)), range=highest-lowest, hue;
  if(b>=r && b>=g) hue=4+(r-g)/range;
  else if(r>=g) hue=(g-b)/range;
  else hue=2+(b-r)/range;
  hue+=degrees/60;
  while(hue<0) hue+=6;
  while(hue>=6) hue-=6;

  /* each channel is full within 1 of its own place on the wheel, and gone by 2 */
  for(int channel=0; channel<3; channel++){
    float distance=hue-2*channel;
    if(distance>3) distance-=6;
    if(distance<-3) distance+=6;
    to[channel]=lowest+range*limit_0_to_1(2-magnitude(distance));
  }

  /* how bright it looks, by the usual formula for screens; tone it down if that is too much */
  float light=.2126f*power(to[0]/255,2.2f)+.7152f*power(to[1]/255,2.2f)+.0722f*power(to[2]/255,2.2f);
  if(light>most_light){
    float scale=power(most_light/light,.4545f);
    for(int channel=0; channel<3; channel++) to[channel]*=scale;
  }
}

/* Turn every colour the same number of degrees round the colour wheel. Yellows and greens look far
 * brighter than blue, so they are toned down to keep the white tips clear. */
TH_API(th_set_hue) void th_set_hue(float degrees){
  while(degrees<0) degrees+=360;
  while(degrees>=360) degrees-=360;
  for(int layer=0; layer<LAYERS; layer++) for(int place=0; place<PLACES; place++)
    turn_colour(ORIGINAL_COLOURS[layer][place],colours[layer][place],degrees,place==MIDDLE ? .34f : .62f);
  colours_ready=1;
  forget_line_pixels();
}

/* One channel (0 red, 1 green, 2 blue) of the colour for a sound this far `left` or `right`, each 0 to 1. */
static inline float colour_for(int layer, int channel, float left, float right){
  const float (*c)[3]=(const float (*)[3])colours[layer];
  return c[MIDDLE][channel]+left*(c[LEFT][channel]-c[MIDDLE][channel])+right*(c[RIGHT][channel]-c[MIDDLE][channel]);
}

/* ======================== Drawing ======================== */

/* What th_render() was asked for, and where things go. Sizes are in pixels. */
typedef struct {
  int width, height;
  int features;              /* TH_ flags */
  int edge;                  /* width of the flashing strip at each side */
  int ground;                /* the row where the hills stand and the history starts */
  int top_strip;             /* height of the expected notes; the peak marks hang below it */
  int thickness;             /* of the brackets and the line along the ground */
  float full_height;         /* of the tallest possible hill */
  float inner_width;         /* between the strips */
  float left_band, right_band;
  float pixels_per_band;
} View;

/* Work out which bands each column shows, and everything that depends only on the column. */
static void prepare_columns(View v){
  for(int x=0; x<v.width; x++){
    float place=v.left_band+(v.right_band-v.left_band)*(x-(float)v.edge+.5f)/v.inner_width;
    place=smaller(larger(place,1),BANDS-3.01f);      /* the curve needs a band before and two after */
    int band=(int)place;
    float between=place-band;
    th.column_band[x]=band;
    th.column_blend[x]=(int)(256*between);

    /* a smooth curve through the bands (a Catmull-Rom spline) */
    float h0=th.height[band-1], h1=th.height[band], h2=th.height[band+1], h3=th.height[band+2];
    float curve=h1+.5f*between*(h2-h0+between*(2*h0-5*h1+4*h2-h3+between*(3*(h1-h2)+h3-h0)));
    th.column_height[x]=v.full_height*larger(0,curve);

    float settled=v.full_height*(th.settled[band]*(1-between)+th.settled[band+1]*between);
    th.column_settled[x]=(v.features&TH_NEWNESS) ? smaller(th.column_height[x],settled) : th.column_height[x];

    /* sounds near the middle count as in the middle */
    float side=th.side[band]*(1-between)+th.side[band+1]*between;
    side=magnitude(side)<.16f ? 0 : (side<0 ? side+.16f : side-.16f)*1.6f;
    th.column_side[x]=(v.features&TH_STEREO) ? larger(-1,smaller(1,side)) : 0;

    th.column_harmony[x]=(v.features&TH_HARMONY) ? th.harmony[band]*(1-between)+th.harmony[band+1]*between : 0;
    th.column_peak[x]=0;
    th.column_expected[x]=0;
  }

  /* on steep slopes, spread the edge of the hill over more rows, so that it looks smooth */
  for(int x=0; x<v.width; x++){
    float after=th.column_height[x+1<v.width ? x+1 : x], before=th.column_height[x ? x-1 : 0];
    float slope=after-before;
    th.column_softness[x]=1/square_root(1+.25f*slope*slope);
  }

  /* below a certain height a column is one plain colour, so it needs no blending */
  for(int x=v.edge; x<v.width-v.edge; x++){
    float side=th.column_side[x], left=larger(0,-side), right=larger(0,side);
    th.column_plain_top[x]=smaller(th.column_settled[x],th.column_height[x]-.5f/th.column_softness[x]);
    th.column_colour[x]=pixel(
      colour_for(HILLS,0,left,right),
      colour_for(HILLS,1,left,right),
      colour_for(HILLS,2,left,right));
  }
}

/* Put a soft-edged mark, 2 * `half_width` wide, on the columns around a band. */
static void mark_columns(View v, float *columns, float band, float half_width, float brightness, float scale){
  float middle=v.edge+(band-v.left_band)*v.pixels_per_band;
  for(int x=(int)(middle-half_width-1); x<=(int)(middle+half_width+1); x++)
    if(x>=v.edge && x<v.width-v.edge)
      columns[x]=larger(columns[x],brightness*limit_0_to_1(half_width-magnitude(x-middle)+.5f)*scale);
}

static void mark_peaks_and_expected_notes(View v){
  for(int i=0; i<MAX_PEAKS; i++){
    const Peak *peak=&th.peaks[i];
    if(!(peak->age>5 && peak->strength>0)) continue;
    float half_width=larger(1.2f,v.pixels_per_band*1.1f);
    float scale=peak->harmonising && (v.features&TH_HARMONY) ? 2.f : 1.f;
    mark_columns(v,th.column_peak,peak->position,half_width,peak_brightness(peak,2.4f),scale);
  }

  if(v.features&TH_EXPECTED) for(int s=0; s<SEMITONES; s++) if(th.expected[s]>.12f){
    float half_width=larger(1.5f,v.pixels_per_band*1.5f);
    mark_columns(v,th.column_expected,s*BANDS_PER_SEMITONE,half_width,limit_0_to_1((th.expected[s]-.12f)*2.2f),1);
  }
}

/* Work out the glow behind the hills, which is the same on every row. Returns the height of the tallest hill. */
static float prepare_glow(View v){
  float tallest=0;
  for(int x=0; x<v.width; x++){
    float side=th.column_side[x], left=larger(0,-side), right=larger(0,side), glow=0;
    tallest=larger(tallest,th.column_height[x]);
    if(v.features&TH_GLOW){
      glow=th.column_height[x]/v.full_height;
      glow=smaller((.13f+glow)*glow*2.1f,.8f);
    }
    int in_strip=x<v.edge || x>=v.width-v.edge;
    th.column_glow[x]=in_strip ? NEARLY_BLACK : pixel(
      3+glow*colour_for(GLOW,0,left,right),
      4+glow*colour_for(GLOW,1,left,right),
      12+glow*colour_for(GLOW,2,left,right));
  }
  return tallest;
}

/* Draw one row of the expected notes, as pale marks along the top. */
static void draw_expected_row(View v, u32 *row){
  for(int x=v.edge; x<v.width-v.edge; x++) if(th.column_expected[x]>0){
    float light=th.column_expected[x];
    u32 p=row[x];
    row[x]=pixel(red_of(p)+light*125,green_of(p)+light*150,blue_of(p)+light*105);
  }
}

/* Draw one row, `y` from the top, of the peak marks and the brackets that join them. */
static void draw_peak_row(View v, u32 *row, int y){
  int show_peaks=v.features&TH_PEAKS, show_harmony=v.features&TH_HARMONY;
  int in_bracket=y<v.top_strip+v.thickness;          /* the bar along the top of a bracket */
  int in_bracket_end=y<v.top_strip*1.35f;            /* the short legs that point to its notes */

  for(int x=v.edge; x<v.width-v.edge; x++){
    u32 p=row[x];
    float r=red_of(p), g=green_of(p), b=blue_of(p);
    if(show_peaks && th.column_peak[x]>0){
      float light=smaller(th.column_peak[x],1)*150;
      r+=light; g+=light; b+=light*.7f;
    }
    if(show_harmony && in_bracket){
      float light=th.column_harmony[x]*225;
      r=larger(r,light); g=larger(g,light); b=larger(b,light);
    }
    if(show_harmony && in_bracket_end && th.column_peak[x]>1) r=g=b=225;
    row[x]=pixel(r,g,b);
  }
}

/* Draw one row of the hills, `up` pixels above the ground. */
static void draw_hill_row(View v, u32 *row, float up){
  for(int x=v.edge; x<v.width-v.edge; x++){
    if(up<=th.column_plain_top[x]){ row[x]=th.column_colour[x]; continue; }
    float top=th.column_height[x], settled=th.column_settled[x];
    if(top<up-1) continue;

    /* how much of this pixel the hill covers, 0 to 1 */
    float cover=limit_0_to_1((top-up)*th.column_softness[x]+.5f);
    if(cover<=0) continue;

    float side=th.column_side[x], left=larger(0,-side), right=larger(0,side);
    float r=colour_for(HILLS,0,left,right), g=colour_for(HILLS,1,left,right), b=colour_for(HILLS,2,left,right);

    /* turn white from the settled height up to the top */
    float white=limit_0_to_1((up-settled)/(top-settled+1.5f));
    white=white*(1.6f-.6f*white);
    r+=white*(250-r);
    g+=white*(250-g);
    b+=white*(255-b);

    u32 p=row[x];
    float behind_r=red_of(p), behind_g=green_of(p), behind_b=blue_of(p);
    row[x]=pixel(behind_r+cover*(r-behind_r),behind_g+cover*(g-behind_g),behind_b+cover*(b-behind_b));
  }
}

/* The upper part of the picture: hills, glow, peak marks, brackets, expected notes and flashes. */
static void draw_hills(View v){
  prepare_columns(v);
  mark_peaks_and_expected_notes(v);
  float tallest=prepare_glow(v);
  float bass=(v.features&TH_PULSES) ? th.bass_pulse : 0, treble=(v.features&TH_PULSES) ? th.treble_pulse : 0;

  for(int y=0; y<v.ground; y++){
    u32 *row=th.pixels+y*v.width;
    float up=v.ground-y-.5f;      /* height of the middle of this row above the ground */
    __builtin_memcpy(row,th.column_glow,(unsigned long)v.width*4);

    if(v.edge && up<v.height*.08f) for(int x=0; x<v.edge; x++){
      row[x]=pixel(bass*215+3,bass*215+4,bass*215+12);
      row[v.width-1-x]=pixel(treble*215+3,treble*215+4,treble*215+12);
    }
    if((v.features&TH_EXPECTED) && y<v.top_strip) draw_expected_row(v,row);
    if((v.features&(TH_PEAKS|TH_HARMONY)) && y>=v.top_strip && y<v.top_strip*1.6f) draw_peak_row(v,row,y);
    if(up<=tallest+1) draw_hill_row(v,row,up);
  }
}

/* The colours of one line of history. Worked out once, then kept until the view or the features change. */
static u32 *colour_line(View v, int slot){
  u32 *pixels=th.line_pixels[slot], *band_colours=th.band_colours;
  int features=v.features&(TH_PEAKS|TH_HARMONY|TH_STEREO);
  if(th.line_pixels_for[slot]==features) return pixels;
  th.line_pixels_for[slot]=features;

  /* these turn the stored bytes back into 0 to 1, or -1 to 1; a feature that is off becomes 0 */
  float peak_scale=(features&TH_PEAKS) ? 1.f/255 : 0;
  float harmony_scale=(features&TH_HARMONY) ? 1.f/255 : 0;
  float side_scale=(features&TH_STEREO) ? 1.f/127.5f : 0;

  /* colour the bands in view... */
  for(int band=th.column_band[v.edge]; band<=th.column_band[v.width-1-v.edge]+1; band++){
    u8 *line=th.lines[slot][band];
    float height=line[LINE_HEIGHT]/255.f;
    float peak=line[LINE_PEAK]*peak_scale*.8f;
    float harmony=line[LINE_HARMONY]*harmony_scale;
    float side=(line[LINE_SIDE]-127.5f)*side_scale;
    float left=limit_0_to_1((-side-.16f)*1.6f), right=limit_0_to_1((side-.16f)*1.6f);

    float light=smaller(smaller(height*(.5f+1.2f*height),.8f)+.5f*harmony*(.7f+height),1);
    float r=3+light*colour_for(TRAILS,0,left,right);
    float g=4+light*colour_for(TRAILS,1,left,right);
    float b=12+light*colour_for(TRAILS,2,left,right);
    band_colours[band]=pixel(r+peak*(225-r),g+peak*(232-g),b+peak*(240-b));
  }

  /* ...then blend them into columns */
  for(int x=v.edge; x<v.width-v.edge; x++){
    int band=th.column_band[x];
    u32 blend=(u32)th.column_blend[x];
    pixels[x]=mix_pixels(band_colours[band],band_colours[band+1],256-blend,blend);
  }
  return pixels;
}

static void fill_row(u32 *row, int from, int to, u32 colour){
  for(int x=from; x<to; x++) row[x]=colour;
}

/* The lower part of the picture: a line along the ground, then the history, newest at the top, flowing down. */
static void draw_history(View v, float seconds){
  float lines_per_second=th.sample_rate/(HOP*2.f);
  /* how far we are towards the next line, 0 to 1, so that it flows smoothly rather than in jumps */
  float progress=((th.step_count&1)*HOP+th.samples_waiting)/(HOP*2.f);
  int rows=v.height-v.ground;
  int show_pulses=(v.features&TH_PULSES)!=0;
  const float *ground_colour=colours[HILLS][MIDDLE];

  for(int y=v.ground; y<v.height; y++){
    u32 *row=th.pixels+y*v.width;
    if(y-v.ground<v.thickness*.5f){
      fill_row(row,0,v.width,NEARLY_BLACK);
      fill_row(row,v.edge,v.width-v.edge,pixel(ground_colour[0],ground_colour[1],ground_colour[2]));
      continue;
    }

    /* which moment is this row? It lies between line `age` (0 is the newest) and the one before it */
    float down=(y-v.ground+.5f)/rows;
    float lines_ago=down*seconds*lines_per_second+progress;
    int age=(int)lines_ago;
    float between=lines_ago-age;
    if(!(v.features&TH_HISTORY) || age+2>(int)th.line_count || age+2>HISTORY_LINES){
      fill_row(row,0,v.width,NEARLY_BLACK);
      continue;
    }
    int newer=(int)((th.line_count-1-age)%HISTORY_LINES);
    int older=(int)((th.line_count-2-age+HISTORY_LINES)%HISTORY_LINES);

    float fade=down>.7f ? (1-down)/.3f : 1;      /* towards the bottom */
    u32 older_weight=(u32)(between*fade*256), newer_weight=(u32)(fade*256)-older_weight;
    u32 *newer_pixels=colour_line(v,newer), *older_pixels=colour_line(v,older);
    for(int x=v.edge; x<v.width-v.edge; x++)
      row[x]=mix_pixels(newer_pixels[x],older_pixels[x],newer_weight,older_weight);

    float bass=th.line_pulses[newer][0]*.84f*fade*show_pulses;
    float treble=th.line_pulses[newer][1]*.84f*fade*show_pulses;
    fill_row(row,0,v.edge,pixel(bass+3,bass+4,bass+12));
    fill_row(row,v.width-v.edge,v.width,pixel(treble+3,treble+4,treble+12));
  }
}

/* Draw the picture into th_pixels().
 *
 *   width, height   in pixels, from 16 x 32 up to MAX_WIDTH x MAX_HEIGHT. Larger is cut down to fit.
 *   lowest_hz,
 *   highest_hz      the range to show, from left to right
 *   features        TH_ALL, or a sum of the TH_ flags near the top of this file
 *   seconds         how much history to show; at 48,000 Hz, the last 5.4 are remembered
 *
 * If the size is too small, or the range makes no sense, it does nothing. */
TH_API(th_render) void th_render(int width, int height, float lowest_hz, float highest_hz, int features, float seconds){
  if(width<16 || height<32 || !(lowest_hz>0) || !(highest_hz>lowest_hz)) return;
  if(width>MAX_WIDTH) width=MAX_WIDTH;
  if(height>MAX_HEIGHT) height=MAX_HEIGHT;
  seconds=larger(seconds,0);
  if(!colours_ready) th_set_hue(0);

  View v={ .width=width, .height=height, .features=features };
  v.edge=(features&TH_PULSES) ? width/60+3 : 0;
  v.ground=(features&TH_HISTORY) ? (int)(height*.47f) : (int)(height*.86f);
  v.top_strip=height/26+4;
  v.thickness=height/200+2;
  v.full_height=v.ground-v.top_strip*1.6f;
  v.inner_width=(float)(width-2*v.edge);
  v.left_band=BANDS_PER_OCTAVE*log_base_2(lowest_hz/LOWEST_HZ);
  v.right_band=BANDS_PER_OCTAVE*log_base_2(highest_hz/LOWEST_HZ);
  v.pixels_per_band=v.inner_width/(v.right_band-v.left_band);

  /* the coloured lines of history only fit the view they were made for */
  float view[5]={width,height,lowest_hz,highest_hz,v.edge};
  int changed=0;
  for(int i=0; i<5; i++){ changed|=view[i]!=th.last_view[i]; th.last_view[i]=view[i]; }
  if(changed) forget_line_pixels();

  draw_hills(v);
  draw_history(v,seconds);
}
