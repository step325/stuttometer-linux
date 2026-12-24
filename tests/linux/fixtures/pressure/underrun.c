/*
 * underrun COUNT: plays silence on the first ALSA card and stops feeding it COUNT times.
 * Prints how many underruns the library itself reported. Needs a card (snd-dummy will do).
 */
#include <alsa/asoundlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define FRAMES 1200 /* 25 ms */

static int starve(snd_pcm_t *pcm)
{
	static short silence[2 * FRAMES];

	for (int i = 0; i < 4; i++) {
		snd_pcm_sframes_t written = snd_pcm_writei(pcm, silence, FRAMES);

		if (written < 0)
			return 0;
	}
	usleep(400000); /* the buffer holds 50 ms */
	if (snd_pcm_state(pcm) != SND_PCM_STATE_XRUN)
		return 0;
	return snd_pcm_prepare(pcm) == 0;
}

int main(int argc, char **argv)
{
	int wanted = argc > 1 ? atoi(argv[1]) : 1, seen = 0;
	snd_pcm_t *pcm;

	if (snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0) < 0)
		return 1;
	if (snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, 48000, 0, 50000) < 0)
		return 1;
	for (int i = 0; i < wanted; i++)
		seen += starve(pcm);
	printf("%d\n", seen);
	return 0;
}
