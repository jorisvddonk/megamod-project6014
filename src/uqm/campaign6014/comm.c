//Copyright Paul Reiche, Fred Ford. 1992-2002

/*
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 2 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 */

// JMS 2010: -Commented out a line related to chmmrs in RaceCommunication to avoid vanishing avatars
//			 after encounter in interplanetary.
//
//			 -Some changes to InitCommunication to remove bugs from fighting against Chmmr
//
//			 -Freight transport ships do not disappear after encountering in hyperspace.
//			 -Increased maximum number of communication responses from 8 to 10
//
// JMS 2011: -Changed COMM_ANIM_RATE to 120 fps since hires4x seems to like it... 

// JMS_GFX 2011: Merged the resolution Factor stuff from UQM-HD.

#define COMM_INTERNAL
//#include "port.h"
//#include SDL_INCLUDE(SDL.h)
//#include "libs/graphics/gfxintrn.h"
//#include "libs/graphics/gfx_common.h"
#include "comm.h"
#include "save.h"
#include "campaign6014/compat.h"
#include "campaign6014/screen.h"

#include "build.h"
#include "commanim.h"
#include "commglue.h"
#include "controls.h"
#include "colors.h"
#include "sis.h"
#include "units.h"
#include "encount.h"
#include "endian_uqm.h"
#include "gamestr.h"
#include "options.h"

#include "oscill.h"
#include "settings.h"
#include "setup.h"
#include "sounds.h"
#include "nameref.h"
#include "uqmdebug.h"
#include "tzo/uqm-questmark.h"
#include "libs/graphics/gfx_common.h"
#include "libs/inplib.h"
#include "libs/sound/sound.h"
#include "libs/sound/trackplayer.h"
#include "libs/log.h"
#include "libs/mathlib.h"

#include <ctype.h>

/* Project 6014 places the playback track directly below the conversation
 * picture, using a strip of the blue response area. MegaMod's comm.h puts
 * SLIDER_Y at RES_SCALE(107), which is inside p6014's HD frames (474px high
 * at 4x); derive the strip from the loaded picture and track frames so it
 * stays below the picture in SD, 2x and 4x. */
static COORD
comm_slider_y (void)
{
	RECT r;

	if (CommData.AlienFrame != NULL
			&& GetFrameRect (CommData.AlienFrame, &r))
		return r.extent.height;

	return (107 << RESOLUTION_FACTOR) + RES_CASE (0, 23, 46);
}

static SIZE
comm_slider_height (void)
{
	RECT r;

	if (ActivityFrame != NULL
			&& GetFrameRect (SetAbsFrameIndex (ActivityFrame, 5), &r))
		return r.extent.height;

	return RES_CASE (15, 15, 30);
}

static SIZE
comm_slider_width (void)
{
	RECT r;

	if (ActivityFrame != NULL
			&& GetFrameRect (SetAbsFrameIndex (ActivityFrame, 5), &r)
			&& r.extent.width < SIS_SCREEN_WIDTH)
		return r.extent.width;

	return SIS_SCREEN_WIDTH;
}

#undef SLIDER_Y
#undef SLIDER_HEIGHT
#define SLIDER_Y (comm_slider_y ())
#define SLIDER_HEIGHT (comm_slider_height ())

#define MAX_RESPONSES 10 // JMS: Increased this from default 8 to house starbase communications
#define BACKGROUND_VOL \
		(speechVolumeScale == 0.0f ? NORMAL_VOLUME : (NORMAL_VOLUME >> 1))
#define FOREGROUND_VOL NORMAL_VOLUME

// Oscilloscope frame rate
// Should be <= COMM_ANIM_RATE
// XXX: was 32 picked experimentally?
#define OSCILLOSCOPE_RATE   (ONE_SECOND / 32)

// JMS_GFX
#define RESPONSE_EXTRA_Y (RES_CASE(0,12,22))
/* MegaMod's fonts are wider than p6014's, so the reply list needs a bigger
 * left margin (and a correspondingly smaller wrap width) to stay inside the
 * reply panel. */
#define COMM_TEXT_INDENT (16 << RESOLUTION_FACTOR)

// Maximum comm animation frame rate (actual execution rate)
// A gfx frame is not always produced during an execution frame,
// and several animations are combined into one gfx frame.
// The rate was originally 120fps which allowed for more animation
// precision which is ultimately wasted on the human eye anyway.
// The highest known stable animation rate is 40fps, so that's what we use.
//
// JMS: Changed this back to 120 fps since hires4x seems to like it... 
#define COMM_ANIM_RATE   (ONE_SECOND / 120)


/* This symbol, when appearing in alien text, toggles the computer font. */
#define COMPUTER_TOKEN '$'

/* Whether the current conversation uses computer tokens.  Currently only Orz and the Shofixti Colony. */
#define isComputerTokenConv (CommData.AlienConv == ORZ_CONVERSATION || CommData.AlienConv == SHOFIXTICOLONY_CONVERSATION || CommData.TzoDebugComputerTokens)

static CONTEXT AnimContext;

LOCDATA CommData;
UNICODE shared_phrase_buf[2048];
FONT ComputerFont;

static BOOLEAN TalkingFinished;
static BOOLEAN EndCommImmediately;
static CommIntroMode curIntroMode = CIM_DEFAULT;
static TimeCount fadeTime;

typedef struct response_entry
{
	RESPONSE_REF response_ref; // RESPONSE_REF is a uint16 by way of COUNT and UWORD
	TEXT response_text; // TEXT defined in libs/gfxlib.h, a typedef for struct text
	RESPONSE_FUNC response_func; // any pointer-to-void function taking a RESPONSE_REF argument
} RESPONSE_ENTRY;

typedef struct encounter_state
{
	BOOLEAN (*InputFunc) (struct encounter_state *pES);

	COUNT Initialized;
	TimeCount NextTime; // framerate control
	BYTE num_responses;
	BYTE cur_response;
	BYTE top_response;
			// (BYTE)~0: the menu was not drawn yet
	COORD scroll_y;
			// how far down the list of choices is scrolled
	RESPONSE_ENTRY response_list[MAX_RESPONSES];

	UNICODE phrase_buf[1024];
} ENCOUNTER_STATE;

static ENCOUNTER_STATE *pCurInputState;

static BOOLEAN clear_subtitles;
static TEXT SubtitleText;
static const void *last_page_presentation = NULL;
static const UNICODE *last_subtitle;



RECT CommWndRect = {
	// default values; actually inited by HailAlien()
	{0, 0}, //{SIS_ORG_X, SIS_ORG_Y}, // JMS_GFX
	{0, 0}
};

static void ClearSubtitles (void);
static void CheckSubtitles (void);
static void RedrawSubtitles (void);


/* _count_lines - sees how many lines a given input string would take to
 * display given the line wrapping information
 */
static int
_count_lines (TEXT *pText)
{
	SIZE text_width;
	const char *pStr;
	int numLines = 0;
	BOOLEAN eol;

	text_width = CommData.AlienTextWidth;
	SetContextFont (CommData.AlienFont);

	pStr = pText->pStr;
	do
	{
		++numLines;
		pText->pStr = pStr;
		eol = getLineWithinWidth (pText, &pStr, text_width, (COUNT)~0);
	} while (!eol);
	pText->pStr = pStr;

	return numLines;
}

/* The first line of the choices' window: those above are scrolled out. */
static COORD response_min_y;

// status == -1: draw highlighted player dialog option
// status == -2: draw non-highlighted player dialog option
// status == -4: use current context, and baseline from pTextIn
// status ==  1:  draw alien speech; subtitle cache is used
static COORD
add_text (int status, TEXT *pTextIn)
{
	COUNT maxchars, numchars;
	TEXT locText;
	TEXT *pText;
	SIZE leading;
	const char *pStr;
	SIZE text_width;
	int num_lines = 0;
	static COORD last_baseline;
	BOOLEAN eol;
	COUNT computerOn = 0;
	
	BatchGraphics ();

	maxchars = (COUNT)~0;
	if (status == 1)
	{
		/* p6014 caches the subtitle in an offscreen pixmap and then stamps
		 * that pixmap over the comm scene. MegaMod's canvas does not keep
		 * the cache's colour key intact through the stamp, so the cached
		 * background is painted over the scene as a black band behind every
		 * line of speech. Draw straight to the screen instead;
		 * ProcessCommAnimations() already repaints the scene whenever the
		 * subtitle changes (clear_subtitles). */
		last_subtitle = pTextIn->pStr;

		text_width = CommData.AlienTextWidth;
		SetContextFont (CommData.AlienFont);
		GetContextFontLeading (&leading);

		pText = pTextIn;
	}
	else if (GetContextFontLeading (&leading), status <= -4)
	{
		text_width = (SIZE) (SIS_SCREEN_WIDTH - (8 << RESOLUTION_FACTOR) - (TEXT_X_OFFS << 2))
				- COMM_TEXT_INDENT; // JMS_GFX

		pText = pTextIn;
	}
	else
	{
		text_width = (SIZE) (SIS_SCREEN_WIDTH - (8 << RESOLUTION_FACTOR) - (TEXT_X_OFFS << 2))
				- COMM_TEXT_INDENT; // JMS_GFX

		switch (status)
		{
			case -3:
				// Unknown. Never reached; color matches the background color.
				SetContextForeGroundColor (BUILD_COLOR (MAKE_RGB15 (0x00, 0x00, 0x14), 0x01));
				break;
			case -2:
				// Not highlighted dialog options.
				SetContextForeGroundColor (COMM_PLAYER_TEXT_NORMAL_COLOR);
				break;
			case -1:
				// Currently highlighted dialog option.
				SetContextForeGroundColor (COMM_PLAYER_TEXT_HIGHLIGHT_COLOR);
				break;
		}

		maxchars = pTextIn->CharCount;
		locText = *pTextIn;
		locText.baseline.x -= (8 << RESOLUTION_FACTOR) - 4 * RESOLUTION_FACTOR; // JMS_GFX
		locText.CharCount = (COUNT)~0;
		locText.pStr = STR_BULLET;
		if (!((status == -2 || status == -1) && (pTextIn->baseline.y + RESPONSE_EXTRA_Y >= SIS_SCREEN_HEIGHT
				|| pTextIn->baseline.y < response_min_y)))
			font_DrawText (&locText);

		locText = *pTextIn;
		pText = &locText;
		pText->baseline.y -= leading;
	}

	numchars = 0;
	pStr = pText->pStr;

	if (status > 0 && (CommData.AlienTextValign &
			(VALIGN_MIDDLE | VALIGN_BOTTOM)))
	{
		num_lines = _count_lines(pText);
		if (CommData.AlienTextValign == VALIGN_BOTTOM)
			pText->baseline.y -= (leading * num_lines);
		else if (CommData.AlienTextValign == VALIGN_MIDDLE)
			pText->baseline.y -= ((leading * num_lines) / 2);
		if (pText->baseline.y < 0)
			pText->baseline.y = 0;
	}

	do
	{
		pText->pStr = pStr;
		pText->baseline.y += leading;

		eol = getLineWithinWidth (pText, &pStr, text_width, maxchars);

		maxchars -= pText->CharCount;
		if (maxchars != 0)
			--maxchars;
		numchars += pText->CharCount;
		
		if (status <= 0)
		{
			// Player dialog option or (status == -4) other non-alien
			// text.
			if ((pText->baseline.y + RESPONSE_EXTRA_Y) < SIS_SCREEN_HEIGHT
					&& !((status == -2 || status == -1)
						&& pText->baseline.y < response_min_y))
				font_DrawText (pText);

			if (status < -4 && pText->baseline.y >= -status - 10)
			{
				// Never actually reached. Status is never <-4.
				++pStr;
				break;
			}
		}
		else
		{
			// Alien speech
			if (isComputerTokenConv)
			{
				// BW : special case for the Orz conversations
				// the character COMPUTER_TOKEN (currently '$')
                                // is recycled as a marker to
				// switch from and to computer font.
				//
				// JMS: Computer font also used when first encountering Shofixti colony.
				
				const char *ptr;
				RECT rect;
				COORD baselinex = pText->baseline.x;
				COORD width = 0;
				COUNT remChars = pText->CharCount;
			        // Remaining chars until end of line within width
				const char *bakptr;
				COUNT bakChars = remChars;
				COUNT bakcompOn = computerOn;
				FONT bakFont = SetContextFont(ComputerFont);
				
				SetContextFont(bakFont);
				ptr = pText->pStr;
				bakptr = ptr;
				
				// We need to manually center the line because
				// the computer font is larger than the Orzfont
				
				// This loop computes the width of the line
				while (remChars > 0)
					{
						while ((*ptr != COMPUTER_TOKEN) && remChars > 0)
							{
								getCharFromString (&ptr);
								remChars--;
							}
						
						pText->CharCount -= remChars;
						TextRect (pText, &rect, NULL);
						
						width += rect.extent.width;
						
						if (*ptr == COMPUTER_TOKEN)
							{
								getCharFromString (&ptr);
								remChars--;
								computerOn = 1 - computerOn;
								if (computerOn)
									SetContextFont (ComputerFont);
								else
									SetContextFont (CommData.AlienFont);
							}
						pText->CharCount = remChars;
						pText->pStr = ptr;
					}

				// This to simulate a centered line
				pText->baseline.x = baselinex - (width >> 1);
				pText->align = ALIGN_LEFT;
				
				// Put everything back in place for the
				// actual display 
				remChars = bakChars;
				pText->CharCount = bakChars;
				ptr = bakptr;
				pText->pStr = bakptr;
				computerOn = bakcompOn;
				SetContextFont(bakFont);
				
				// This loop is used to look up for $
				while (remChars > 0)
					{
						while ((*ptr != COMPUTER_TOKEN) && remChars > 0)
							{
								getCharFromString (&ptr);
								remChars--;
							}
						
						pText->CharCount -= remChars;
						TextRect (pText, &rect, NULL);
						
						p6014_draw_traced_text (pText,
								     CommData.AlienTextFColor, CommData.AlienTextBColor);
						
						pText->baseline.x += rect.extent.width;
						
						if (*ptr == COMPUTER_TOKEN)
							{
								getCharFromString (&ptr);
								remChars--;
								computerOn = 1 - computerOn;
								if (computerOn)
									SetContextFont (ComputerFont);
								else
									SetContextFont (CommData.AlienFont);
							}
						pText->CharCount = remChars;
						pText->pStr = ptr;
					}
				pText->baseline.x = baselinex;
				pText->align = ALIGN_CENTER;
			}
			else
			{
				// Normal case : other races than Orz
				p6014_draw_traced_text (pText, CommData.AlienTextFColor, CommData.AlienTextBColor);
			}
		}
	} while (!eol && maxchars);
	pText->pStr = pStr;

	if (status == 1)
		last_baseline = pText->baseline.y;

	UnbatchGraphics ();
	return (pText->baseline.y);
}

// This function calculates how much of a string can be fitted within
// a specific width, up to a newline or terminating \0.
// pText is the text to be fitted. pText->CharCount will be set to the
// number of characters that fitted.
// startNext will be filled with the start of the first word that
// doesn't fit in one line, or if an entire line fits, to the character
// past the newline, or if the entire string fits, to the end of the
// string.
// maxWidth is the maximum number of pixels that a line may be wide
//   ASSUMPTION: there are no words in the text wider than maxWidth
// maxChars is the maximum number of characters (not bytes) that are to
// be fitted.
// TRUE is returned if a complete line fitted
// FALSE otherwise
BOOLEAN
getLineWithinWidth(TEXT *pText, const char **startNext,
		SIZE maxWidth, COUNT maxChars)
{
	BOOLEAN eol;
			// The end of the line of text has been reached.
	BOOLEAN done;
			// We cannot add any more words.
	RECT rect;
	COUNT oldCount;
	const char *ptr;
	const char *wordStart;
	UniChar ch;
	COUNT charCount;

	//GetContextClipRect (&rect);

	eol = FALSE;	
	done = FALSE;
	oldCount = 1;
	charCount = 0;
	ch = '\0';
	ptr = pText->pStr;
	for (;;)
	{
		wordStart = ptr;

		// Scan one word.
		for (;;)
		{
			if (*ptr == '\0')
			{
				eol = TRUE;
				done = TRUE;
				break;
			}
			ch = getCharFromString (&ptr);
			eol = ch == '\0' || ch == '\n' || ch == '\r';
			done = eol || charCount >= maxChars;
			if (done || ch == ' ')
				break;
			charCount++;
		}

		oldCount = pText->CharCount;
		pText->CharCount = charCount;
		TextRect (pText, &rect, NULL);
		
		if (rect.extent.width >= maxWidth)
		{
			pText->CharCount = oldCount;
			*startNext = wordStart;
			return FALSE;
		}

		if (done)
		{
			*startNext = ptr;
			return eol;
		}
		charCount++;
				// For the space in between words.
	}
}

static void
DrawSISComWindow (void)
{
	CONTEXT OldContext;

	if (LOBYTE (GLOBAL (CurrentActivity)) != WON_LAST_BATTLE)
	{
		RECT r;

		OldContext = SetContext (SpaceContext);

		r.corner.x = 0;
		r.corner.y = SLIDER_Y + SLIDER_HEIGHT;
		r.extent.width = SIS_SCREEN_WIDTH;
		r.extent.height = SIS_SCREEN_HEIGHT - r.corner.y;
		SetContextForeGroundColor (COMM_PLAYER_BACKGROUND_COLOR);
		DrawFilledRectangle (&r);

		SetContext (OldContext);
	}
}

void
init_communication (void)
{
	// now a no-op
}

void
uninit_communication (void)
{
	// now a no-op
}

static COORD
comm_response_start_y (void)
{
	return SLIDER_Y + SLIDER_HEIGHT + (1 << RESOLUTION_FACTOR);
}

static int
comm_response_line_count (TEXT *pTextIn)
{
	TEXT t;
	const char *pStr;
	COUNT maxchars;
	BOOLEAN eol;
	int lines = 0;
	SIZE text_width = (SIZE) (SIS_SCREEN_WIDTH - (8 << RESOLUTION_FACTOR)
			- (TEXT_X_OFFS << 2)) - COMM_TEXT_INDENT;

	if (pTextIn->pStr == NULL)
		return 1;

	t = *pTextIn;
	t.align = ALIGN_LEFT;
	t.CharCount = (COUNT)~0;
	maxchars = pTextIn->CharCount;
	pStr = t.pStr;
	do
	{
		t.pStr = pStr;
		eol = getLineWithinWidth (&t, &pStr, text_width, maxchars);
		maxchars -= t.CharCount;
		if (maxchars != 0)
			--maxchars;
		++lines;
	} while (!eol && maxchars);
	return lines;
}

/* The list of choices scrolls by lines, not by choices: a long choice that
 * does not fit whole shows the lines that do, instead of leaving half of the
 * window empty. Positions are those of the baselines, 0 for the first line
 * of the list; pES->scroll_y is the position at the top of the window. */

static COORD
comm_response_view_height (SIZE leading)
{	/* the last position that still shows, as add_text() decides it */
	return SIS_SCREEN_HEIGHT - RESPONSE_EXTRA_Y - 1
			- comm_response_start_y () - leading;
}

static void
comm_scroll_responses (ENCOUNTER_STATE *pES, SIZE leading,
		COORD *positions, COORD *last)
{
	COORD view = comm_response_view_height (leading);
	COORD y = 0;
	COORD sel_top = 0;
	COORD sel_bottom = 0;
	COORD wanted;
	BYTE response;

	for (response = 0; response < pES->num_responses; ++response)
	{
		int lines = comm_response_line_count (
				&pES->response_list[response].response_text);

		positions[response] = y;
		*last = y + (lines > 0 ? lines - 1 : 0) * leading;
		if (response == pES->cur_response)
		{
			sel_top = y;
			sel_bottom = *last;
		}
		y = *last + leading + RESPONSE_EXTRA_Y;
	}

	/* Move as little as possible to show the whole selected choice; its
	 * beginning if it is taller than the window. */
	wanted = pES->scroll_y;
	if (sel_bottom > wanted + view)
		wanted = sel_bottom - view;
	if (sel_top < wanted)
		wanted = sel_top;
	if (wanted != pES->scroll_y && wanted != sel_top)
	{	/* start on a whole line */
		for (response = 0; response < pES->num_responses; ++response)
		{
			COORD end = (response + 1 < pES->num_responses ?
					positions[response + 1] - RESPONSE_EXTRA_Y : *last + 1);

			for (y = positions[response]; y < end && y < wanted; y += leading)
				;
			if (y < end)
			{
				wanted = y;
				break;
			}
		}
	}
	pES->scroll_y = wanted;
}

static void
RefreshResponses (ENCOUNTER_STATE *pES)
{
	COORD positions[MAX_RESPONSES] = { 0 };
	COORD last = 0;
	BYTE response;
	SIZE leading;
	STAMP s;

	SetContext (SpaceContext);
	GetContextFontLeading (&leading);
	BatchGraphics ();

	comm_scroll_responses (pES, leading, positions, &last);
	DrawSISComWindow ();
	response_min_y = comm_response_start_y () + leading;
	for (response = 0; response < pES->num_responses; ++response)
	{
		TEXT *text = &pES->response_list[response].response_text;

		text->baseline.x = TEXT_X_OFFS + (8 << RESOLUTION_FACTOR)
				+ COMM_TEXT_INDENT; // JMS_GFX
		text->baseline.y = response_min_y + positions[response]
				- pES->scroll_y;
		text->align = ALIGN_LEFT;

		/* add_text() leaves out the lines above and below the window */
		add_text (response == pES->cur_response ? -1 : -2, text);
	}

	if (pES->scroll_y > 0)
	{
		RECT r;

		s.origin.y = SLIDER_Y + SLIDER_HEIGHT + 1;
		s.frame = SetAbsFrameIndex (ActivityFrame, 6);
		GetFrameRect (s.frame, &r);
		s.origin.x = SIS_SCREEN_WIDTH - r.extent.width - 1;
		DrawStamp (&s);
	}
	if (last > pES->scroll_y + comm_response_view_height (leading))
	{
		RECT r;

		s.origin.y = SIS_SCREEN_HEIGHT - 2;
		s.frame = SetAbsFrameIndex (ActivityFrame, 7);
		GetFrameRect (s.frame, &r);
		s.origin.x = SIS_SCREEN_WIDTH - r.extent.width - 1;
		DrawStamp (&s);
	}

	UnbatchGraphics ();
}

static void
FeedbackPlayerPhrase (UNICODE *pStr)
{
	SetContext (SpaceContext);
	
	BatchGraphics ();
	DrawSISComWindow ();
	if (pStr[0])
	{
		TEXT ct;

		ct.baseline.x = SIS_SCREEN_WIDTH >> 1;
		ct.baseline.y = SLIDER_Y + SLIDER_HEIGHT + (13 << RESOLUTION_FACTOR); // JMS_GFX
		ct.align = ALIGN_CENTER;
		ct.CharCount = (COUNT)~0;

		ct.pStr = GAME_STRING (FEEDBACK_STRING_BASE);
				// "(In response to your statement)"
		SetContextForeGroundColor (COMM_RESPONSE_INTRO_TEXT_COLOR);
		font_DrawText (&ct);

		ct.baseline.y += (16 << RESOLUTION_FACTOR); // JMS_GFX
		SetContextForeGroundColor (COMM_FEEDBACK_TEXT_COLOR);
		ct.pStr = pStr;
		add_text (-4, &ct);
	}
	UnbatchGraphics ();
}

static void
InitSpeechGraphics (void)
{
	InitOscilloscope (SetAbsFrameIndex (ActivityFrame, 9));

	InitSlider (0, SLIDER_Y, comm_slider_width (),
			SetAbsFrameIndex (ActivityFrame, 5),
			SetAbsFrameIndex (ActivityFrame, 2));
	/* Force the first DrawSlider() of this conversation even if the track
	 * offset happens to match the previous one. */
	SetSliderImage (SetAbsFrameIndex (ActivityFrame, 2));
}

static void
UpdateSpeechGraphics (void)
{
	static TimeCount NextTime;
	CONTEXT OldContext;

	if (GetTimeCounter () < NextTime)
		return; // too early

	NextTime = GetTimeCounter () + OSCILLOSCOPE_RATE;

	OldContext = SetContext (RadarContext);
	DrawOscilloscope ();
	SetContext (SpaceContext);
	DrawSlider ();
	SetContext (OldContext);
}

static void
UpdateAnimations (bool paused)
{
	static TimeCount NextTime;
	CONTEXT OldContext;
	BOOLEAN change;

	if (GetTimeCounter () < NextTime)
		return; // too early

	NextTime = GetTimeCounter () + COMM_ANIM_RATE;

	OldContext = SetContext (AnimContext);
	BatchGraphics ();
	// Advance and draw ambient, transit and talk animations
	change = ProcessCommAnimations (clear_subtitles, paused);
	if (change)
		RedrawSubtitles ();
	UnbatchGraphics ();
	clear_subtitles = FALSE;
	SetContext (OldContext);
}

static void
UpdateCommGraphics (void)
{
	UpdateAnimations (false);
	UpdateSpeechGraphics ();
}

// Derived from INPUT_STATE_DESC
typedef struct talking_state
{
	// Fields required by DoInput()
	BOOLEAN (*InputFunc) (struct talking_state *);

	TimeCount NextTime;  // framerate control
	COUNT waitTrack;
	bool rewind;
	bool seeking;
	bool ended;

} TALKING_STATE;

static BOOLEAN
DoTalkSegue (TALKING_STATE *pTS)
{
	bool left = false;
	bool right = false;
	COUNT curTrack;

	if (GLOBAL (CurrentActivity) & CHECK_ABORT)
	{
		pTS->ended = true;
		return FALSE;
	}
	
	if (PulsedInputState.menu[KEY_MENU_CANCEL])
	{
		JumpTrack ();
		pTS->ended = true;
		return FALSE;
	}

	if (optSmoothScroll == OPT_PC)
	{
		left = PulsedInputState.menu[KEY_MENU_LEFT] != 0;
		right = PulsedInputState.menu[KEY_MENU_RIGHT] != 0;
	}
	else if (optSmoothScroll == OPT_3DO)
	{
		left = CurrentInputState.menu[KEY_MENU_LEFT] != 0;
		right = CurrentInputState.menu[KEY_MENU_RIGHT] != 0;
	}

#if DEMO_MODE || CREATE_JOURNAL
	left = false;
	right = false;
#endif

	if (right)
	{
		SetSliderImage (SetAbsFrameIndex (ActivityFrame, 3));
		if (optSmoothScroll == OPT_PC)
			FastForward_Page ();
		else if (optSmoothScroll == OPT_3DO)
			FastForward_Smooth ();
		pTS->seeking = true;
	}
	else if (left || pTS->rewind)
	{
		pTS->rewind = false;
		SetSliderImage (SetAbsFrameIndex (ActivityFrame, 4));
		if (optSmoothScroll == OPT_PC)
			FastReverse_Page ();
		else if (optSmoothScroll == OPT_3DO)
			FastReverse_Smooth ();
		pTS->seeking = true;
	}
	else if (pTS->seeking)
	{
		// This is only done once the seeking is over (in the smooth
		// scroll case, once the user releases the seek button)
		pTS->seeking = false;
		SetSliderImage (SetAbsFrameIndex (ActivityFrame, 2));
	}
	else
	{
		// This used to have a buggy guard condition, which
		// would cause the animations to remain paused in a couple cases
		// after seeking back to the beginning.
		// Broken cases were: Syreen "several hours later" and Starbase
		// VUX Beast analysis by the scientist.
		CheckSubtitles ();
	}

	// XXX: When seeking, all animations (talking and ambient) stop
	// progressing. This is an original 3DO behavior, and I see no
	// reason why the animations cannot continue while seeking.
	UpdateAnimations (pTS->seeking);
	UpdateSpeechGraphics ();

	curTrack = PlayingTrack ();
	pTS->ended = !pTS->seeking && !curTrack;

	SleepThreadUntil (pTS->NextTime);
	// Need a high enough framerate for 3DO smooth seeking
	pTS->NextTime = GetTimeCounter () + ONE_SECOND / 60;

	return pTS->seeking || (curTrack && curTrack <= pTS->waitTrack);
}

static void
runCommAnimFrame (void)
{
	UpdateCommGraphics ();
	SleepThread (COMM_ANIM_RATE);
}

static BOOLEAN
TalkSegue (COUNT wait_track)
{
	TALKING_STATE talkingState;

	// Transition animation to talking state, if necessary
	if (wantTalkingAnim () && haveTalkingAnim ())
	{	
		if (haveTransitionAnim ())
			setRunIntroAnim ();
					
		setRunTalkingAnim ();

		// wait until the transition finishes
		while (runningIntroAnim ())
			runCommAnimFrame ();
	}

	memset (&talkingState, 0, sizeof talkingState);

	if (wait_track == 0)
	{	// Restarting with a rewind
		wait_track = WAIT_TRACK_ALL;
		talkingState.rewind = true;
	}
	else if (!PlayingTrack ())
	{	// initial start of player
		PlayTrack ();
		// Note: MegaMod ships no spoken dialogue clips, so PlayTrack()
		// may leave no subtitle chunks queued. TalkSegue then returns
		// immediately and the player advances phrases manually; do not
		// assert on it (p6014's debug build did).
	}

	// Run the talking controls
	SetMenuSounds (MENU_SOUND_NONE, MENU_SOUND_NONE);
	talkingState.InputFunc = DoTalkSegue;
	talkingState.waitTrack = wait_track;
	DoInput (&talkingState, FALSE);

	ClearSubtitles ();

	if (talkingState.ended)
	{	// reached the end; set STOP icon
		SetSliderImage (SetAbsFrameIndex (ActivityFrame, 8));
	}

	// transition back to silent, if necessary
	if (runningTalkingAnim ())
		setStopTalkingAnim ();

	// Wait until the animation task stops "talking"
	while (runningTalkingAnim ())
		runCommAnimFrame ();

	return talkingState.ended;
}

static void
CommIntroTransition (void)
{
	if (curIntroMode == CIM_CROSSFADE_SCREEN)
	{
		ScreenTransition (3, NULL);
		UnbatchGraphics ();
	}
	else if (curIntroMode == CIM_CROSSFADE_SPACE)
	{
		RECT r;
		r.corner.x = SIS_ORG_X;
		r.corner.y = SIS_ORG_Y;
		r.extent.width = SIS_SCREEN_WIDTH;
		r.extent.height = SIS_SCREEN_HEIGHT;
		ScreenTransition (3, &r);
		UnbatchGraphics ();
	}
	else if (curIntroMode == CIM_CROSSFADE_WINDOW)
	{
		ScreenTransition (3, &CommWndRect);
		UnbatchGraphics ();
	}
	else if (curIntroMode == CIM_FADE_IN_SCREEN)
	{
		UnbatchGraphics ();
		FadeScreen (FadeAllToColor, fadeTime);
	}
	else
	{	// Uknown transition
		// Have to unbatch anyway or no more graphics, ever
		UnbatchGraphics ();
		assert (0 && "Unknown comm intro transition");
	}

	// Reset the mode for next time. Everything that needs a
	// different one will let us know.
	curIntroMode = CIM_DEFAULT;
}

void
AlienTalkSegue (COUNT wait_track)
{
	// this skips any talk segues that follow an aborted one
	if ((GLOBAL (CurrentActivity) & CHECK_ABORT) || TalkingFinished)
		return;

	if (!pCurInputState->Initialized)
	{
		InitSpeechGraphics ();
		SetColorMap (GetColorMapAddress (CommData.AlienColorMap));
		SetContext (AnimContext);
		
		// JMS: Shofixti Colony comm screen is blacked out upon the first encounter.
		if (!(CommData.AlienConv == SHOFIXTICOLONY_CONVERSATION && GET_GAME_STATE (SHOFIXTI_COLONY_MET) == 0))
			DrawAlienFrame (NULL, 0, TRUE);
		
		UpdateSpeechGraphics ();
		CommIntroTransition ();
		
		pCurInputState->Initialized = TRUE;

		if (!CommData.TzoOwnsMusic)
			PlayMusic (CommData.AlienSong, TRUE, 1);
		SetMusicVolume (BACKGROUND_VOL);

		InitCommAnimations ();

		LastActivity &= ~CHECK_LOAD;
	}
	
	TalkingFinished = TalkSegue (wait_track);
	if (TalkingFinished)
		FadeMusic (FOREGROUND_VOL, ONE_SECOND);
}


void
EndCommConversation (void)
{
	P6014_LOG ("QuestVM: EndCommConversation called");
	TalkingFinished = TRUE;
	EndCommImmediately = TRUE;
}

void
EndCommConversationAfterTracks (void)
{
	P6014_LOG ("Comm: EndCommConversationAfterTracks called");
	/* Leave TalkingFinished FALSE so DoCommunication runs AlienTalkSegue
	 * over any queued tracks/subtitles before honouring EndCommImmediately. */
	EndCommImmediately = TRUE;
}

typedef struct summary_state
{
	// standard state required by DoInput
	BOOLEAN (*InputFunc) (struct summary_state *pSS);

	// extended state
	BOOLEAN Initialized;
	BOOLEAN PrintNext;
	SUBTITLE_REF NextSub;
	const UNICODE *LeftOver;

} SUMMARY_STATE;

/* Removes the computer tokens from a prepared text line. */
static void removeComputerTokens(TEXT *pText)
{
    static char buffer[512];
    const char *ptr = pText->pStr;
    char *ptr2 = buffer;
    char *pend = buffer + sizeof(buffer) - 1;
    COUNT remChars = pText->CharCount;
    COUNT usedChars = 0;
    
    while (remChars > 0)
    {
        UniChar ch = getCharFromString(&ptr);
        remChars--;
        
        if (ch != COMPUTER_TOKEN)
        {
            int used = getStringFromChar(ptr2, pend - ptr2, ch);
            if (used > 0)
            {
                ptr2 += used;
                usedChars++;
            }
        }
    }
    
    *ptr2 = 0;
    pText->CharCount = usedChars;
    pText->pStr = buffer;
}

static BOOLEAN
DoConvSummary (SUMMARY_STATE *pSS)
{
	P6014_SCREEN (P6014_SCREEN_COMM);

#define DELTA_Y_SUMMARY ((8 << RESOLUTION_FACTOR) - 2 * RESOLUTION_FACTOR) // JMS_GFX
//#define MAX_SUMM_ROWS ((SIS_SCREEN_HEIGHT - SLIDER_Y - SLIDER_HEIGHT) / DELTA_Y_SUMMARY
#define MAX_SUMM_ROWS (SLIDER_Y	/ DELTA_Y_SUMMARY) - (1 << RESOLUTION_FACTOR) // JMS_GFX

	if (!pSS->Initialized)
	{
		pSS->PrintNext = TRUE;
		pSS->NextSub = GetFirstTrackSubtitle ();
		pSS->LeftOver = NULL;
		pSS->InputFunc = DoConvSummary;
		pSS->Initialized = TRUE;
		DoInput (pSS, FALSE);
	}
	else if (GLOBAL (CurrentActivity) & CHECK_ABORT)
	{
		return FALSE; // bail out
	}
	else if (PulsedInputState.menu[KEY_MENU_SELECT]
			|| PulsedInputState.menu[KEY_MENU_CANCEL]
			|| PulsedInputState.menu[KEY_MENU_RIGHT])
	{
		if (pSS->NextSub)
		{	// we want the next page
			pSS->PrintNext = TRUE;
		}
		else
		{	// no more, we are done
			return FALSE;
		}
	}
	else if (pSS->PrintNext)
	{	// print the next page
		RECT r;
		TEXT t;
		int row;

		r.corner.x = 0;
		r.corner.y = 0;
		r.extent.width = SIS_SCREEN_WIDTH;
		r.extent.height = SLIDER_Y; //SIS_SCREEN_HEIGHT - SLIDER_Y - SLIDER_HEIGHT + (2 << RESOLUTION_FACTOR) + 16 * RESOLUTION_FACTOR; // JMS_GFX

		SetContext (AnimContext);
		SetContextForeGroundColor (COMM_HISTORY_BACKGROUND_COLOR);
		DrawFilledRectangle (&r);

		SetContextForeGroundColor (COMM_HISTORY_TEXT_COLOR);

		r.extent.width -= 2 + 2;
		t.baseline.x = 2 << RESOLUTION_FACTOR; // JMS_GFX
		t.align = ALIGN_LEFT;
		t.baseline.y = DELTA_Y_SUMMARY;
		SetContextFont (TinyFont);

		for (row = 0; row < MAX_SUMM_ROWS && pSS->NextSub;
				++row, pSS->NextSub = GetNextTrackSubtitle (pSS->NextSub))
		{
			const char *next = NULL;

			if (pSS->LeftOver)
			{	// some text left from last subtitle
				t.pStr = pSS->LeftOver;
				pSS->LeftOver = NULL;
			}
			else
			{
				t.pStr = GetTrackSubtitleText (pSS->NextSub);
				if (!t.pStr)
					continue;
			}

			t.CharCount = (COUNT)~0;
			for ( ; row < MAX_SUMM_ROWS &&
					!getLineWithinWidth (&t, &next, r.extent.width, (COUNT)~0);
					++row)
			{
                                if (isComputerTokenConv)
                                    removeComputerTokens(&t);
				font_DrawText (&t);
				t.baseline.y += DELTA_Y_SUMMARY;
				t.pStr = next;
				t.CharCount = (COUNT)~0;
			}

			if (row >= MAX_SUMM_ROWS)
			{	// no more space on screen, but some text left over
				// from the current subtitle
				pSS->LeftOver = next;
				break;
			}
		
			// this subtitle fit completely
                        if (isComputerTokenConv)
                            removeComputerTokens(&t);
			font_DrawText (&t);
			t.baseline.y += DELTA_Y_SUMMARY;
		}

		if (row >= MAX_SUMM_ROWS && (pSS->NextSub || pSS->LeftOver))
		{	// draw *MORE*
			TEXT mt;
			UNICODE buffer[80];

			mt.baseline.x = SIS_SCREEN_WIDTH >> 1;
			mt.baseline.y = t.baseline.y;
			mt.align = ALIGN_CENTER;
			snprintf (buffer, sizeof (buffer), "%s%s%s", // "MORE"
					STR_MIDDLE_DOT, GAME_STRING (FEEDBACK_STRING_BASE + 1),
					STR_MIDDLE_DOT);
			mt.pStr = buffer;
			SetContextForeGroundColor (COMM_MORE_TEXT_COLOR);
			font_DrawText (&mt);
		}


		pSS->PrintNext = FALSE;
	}
	else
	{
		SleepThread (ONE_SECOND / 20);
	}

	return TRUE; // keep going
}

/**
 * Called when the player presses the select button on a response.
 * Edits ENCOUNTER_STATE's response list to add the response indicated by
 * its cur_response value to its phrase_buf...
 * calls FeedbackPlayerPhrase on its phrase_buf...
 * sets the music and some graphics appropriately...
 * calls that item's response_func with the response_ref it started with
 * That is, it primes the next set of selections.
 */
static void
SelectResponse (ENCOUNTER_STATE *pES)
{
	TEXT *response_text =
			&pES->response_list[pES->cur_response].response_text;
	utf8StringCopy (pES->phrase_buf, sizeof pES->phrase_buf,
			response_text->pStr);
	FeedbackPlayerPhrase (pES->phrase_buf);
	StopTrack ();
	ClearSubtitles ();
	SetSliderImage (SetAbsFrameIndex (ActivityFrame, 2));

	FadeMusic (BACKGROUND_VOL, ONE_SECOND);

	TalkingFinished = FALSE;
	pES->num_responses = 0;
	(*pES->response_list[pES->cur_response].response_func)
			(pES->response_list[pES->cur_response].response_ref);
}

// Called when the player presses the cancel button in comm.
static void
SelectConversationSummary (ENCOUNTER_STATE *pES)
{
	SUMMARY_STATE SummaryState;
	
	if (pES)
		FeedbackPlayerPhrase (pES->phrase_buf);

	SummaryState.Initialized = FALSE;
	DoConvSummary (&SummaryState);

	if (pES)
		RefreshResponses (pES);
	clear_subtitles = TRUE;
}

static void
SelectReplay (ENCOUNTER_STATE *pES)
{
	FadeMusic (BACKGROUND_VOL, ONE_SECOND);
	if (pES)
		FeedbackPlayerPhrase (pES->phrase_buf);

	TalkSegue (0);
}

static void
PlayerResponseInput (ENCOUNTER_STATE *pES)
{
	BYTE response;

	if (pES->top_response == (BYTE)~0)
	{
		pES->top_response = 0;
		pES->scroll_y = 0;
		RefreshResponses (pES);
	}

	if (PulsedInputState.menu[KEY_MENU_SELECT])
	{
		SelectResponse (pES);
	}
	else if (PulsedInputState.menu[KEY_MENU_CANCEL] &&
			LOBYTE (GLOBAL (CurrentActivity)) != WON_LAST_BATTLE)
	{
		SelectConversationSummary (pES);
	}
	else
	{
		response = pES->cur_response;
		if (PulsedInputState.menu[KEY_MENU_LEFT])
		{
			SelectReplay (pES);

			if (!(GLOBAL (CurrentActivity) & CHECK_ABORT))
			{
				RefreshResponses (pES);
				FadeMusic (FOREGROUND_VOL, ONE_SECOND);
			}
		}
		else if (PulsedInputState.menu[KEY_MENU_UP])
			response = (BYTE)((response + (BYTE)(pES->num_responses - 1))
					% pES->num_responses);
		else if (PulsedInputState.menu[KEY_MENU_DOWN])
			response = (BYTE)((BYTE)(response + 1) % pES->num_responses);

		if (response != pES->cur_response)
		{
			pES->cur_response = response;
			RefreshResponses (pES);
		}

		UpdateCommGraphics ();

		SleepThreadUntil (pES->NextTime);
		pES->NextTime = GetTimeCounter () + COMM_ANIM_RATE;
	}
}

// Derived from INPUT_STATE_DESC
typedef struct last_replay_state
{
	// Fields required by DoInput()
	BOOLEAN (*InputFunc) (struct last_replay_state *);

	TimeCount NextTime; // framerate control
	TimeCount TimeOut;

} LAST_REPLAY_STATE;

static BOOLEAN
DoLastReplay (LAST_REPLAY_STATE *pLRS)
{
	P6014_SCREEN (P6014_SCREEN_COMM);

	if (GLOBAL (CurrentActivity) & CHECK_ABORT)
		return FALSE;

	if (GetTimeCounter () > pLRS->TimeOut)
		return FALSE; // timed out and done

	if (PulsedInputState.menu[KEY_MENU_CANCEL] &&
			LOBYTE (GLOBAL (CurrentActivity)) != WON_LAST_BATTLE)
	{
		FadeMusic (BACKGROUND_VOL, ONE_SECOND);
		SelectConversationSummary (NULL);
		pLRS->TimeOut = FadeMusic (0, ONE_SECOND * 2) + ONE_SECOND / 60;
	}
	else if (PulsedInputState.menu[KEY_MENU_LEFT])
	{
		SelectReplay (NULL);
		pLRS->TimeOut = FadeMusic (0, ONE_SECOND * 2) + ONE_SECOND / 60;
	}

	UpdateCommGraphics ();
	
	SleepThreadUntil (pLRS->NextTime);
	pLRS->NextTime = GetTimeCounter () + COMM_ANIM_RATE;

	return TRUE;
}

static BOOLEAN
DoCommunication (ENCOUNTER_STATE *pES)
{
	P6014_SCREEN (P6014_SCREEN_COMM);

	SetMenuSounds (MENU_SOUND_UP | MENU_SOUND_DOWN, MENU_SOUND_SELECT);

	// First, finish playing all queued tracks if not done yet
	if (!TalkingFinished)
	{
		AlienTalkSegue (WAIT_TRACK_ALL);
		return TRUE;
	}

	if (EndCommImmediately)
	{
		EndCommImmediately = FALSE;
		P6014_SCREEN (P6014_SCREEN_SOLARSYS);
	}
	else if (pES->num_responses == 0)
	{
		// The player doesn't get a chance to say anything,
		// but can still review alien's last phrases.
		LAST_REPLAY_STATE replayState;

		memset (&replayState, 0, sizeof replayState);
		replayState.TimeOut = FadeMusic (0, ONE_SECOND * 3) + ONE_SECOND / 60;
		replayState.InputFunc = DoLastReplay;
		DoInput (&replayState, FALSE);
		P6014_LOG ("Comm: DoCommunication last replay done");
	}
	else
	{
		PlayerResponseInput (pES);
		return TRUE;
	}

	SetContext (SpaceContext);
	DestroyContext (AnimContext);
	AnimContext = NULL;

	FlushColorXForms ();
	ClearSubtitles ();

	StopMusic ();
	StopSound ();
	StopTrack ();
	SleepThreadUntil (FadeMusic (NORMAL_VOLUME, 0) + ONE_SECOND / 60);

	return FALSE;
}

/**
 * Prepares a response to be displayed for possible selection by the player
 * Usually called via the Response macro, from within a race's response_func.
 * 
 * @param ConstructStr If set, use this string. Otherwise, use the text of
 * the (R-1)st element of ConversationPhrases. Note, this string will lose the
 * reference it gains here - you are responsible for deallocating it.
 */
void
DoResponsePhrase (RESPONSE_REF R, RESPONSE_FUNC response_func,
		UNICODE *ConstructStr)
{
	ENCOUNTER_STATE *pES = pCurInputState;
	RESPONSE_ENTRY *pEntry;

	if (GLOBAL (CurrentActivity) & CHECK_ABORT)
		return;

	if (pES->num_responses >= MAX_RESPONSES)
	{
		log_add (log_Warning, "Comm: more than %d choices, one is left out",
				MAX_RESPONSES);
		return;
	}
			
	if (pES->num_responses == 0)
	{
		pES->cur_response = 0;
		pES->top_response = (BYTE)~0;
	}

	pEntry = &pES->response_list[pES->num_responses];
	pEntry->response_ref = R;
	pEntry->response_text.pStr = ConstructStr;
	if (pEntry->response_text.pStr)
		pEntry->response_text.CharCount = (COUNT)~0;
	else
	{
		STRING locString;
		
		locString = SetAbsStringTableIndex (CommData.ConversationPhrases,
				(COUNT) (R - 1));
		pEntry->response_text.pStr =
				(UNICODE *) GetStringAddress (locString);
		pEntry->response_text.CharCount = GetStringLength (locString);
//#define BVT_PROBLEM
#ifdef BVT_PROBLEM
		if (pEntry->response_text.pStr[pEntry->response_text.CharCount - 1]
				== '\0')
			--pEntry->response_text.CharCount;
#endif /* BVT_PROBLEM */
	}
	pEntry->response_func = response_func;
	P6014_LOG ("C response: ref=%d text=%s", (int) R,
			ConstructStr ? (const char *) ConstructStr : "(phrase)");
	++pES->num_responses;
}

static void
HailAlien (void)
{
	COUNT i;
	ENCOUNTER_STATE ES;

	/* The harness reports "screen=comm" from here: the p6014 conversation
	 * engine (pkunk) runs its own loop and never goes through
	 * DoCommunication, so the marker has to be set on entry. */
	P6014_SCREEN (P6014_SCREEN_COMM);
	FONT PlayerFont, OldFont;
	MUSIC_REF SongRef = 0;
	DWORD tmpseed = (DWORD) GetTimeCounter ();
	
	pCurInputState = &ES;
	memset (pCurInputState, 0, sizeof (*pCurInputState));

	TalkingFinished = FALSE;
	EndCommImmediately = FALSE;

	ES.InputFunc = DoCommunication;
	PlayerFont = LoadFont (PLAYER_FONT);
	ComputerFont = LoadFont (COMPUTER_FONT);

	CommData.AlienFrame = CaptureDrawable (
			LoadGraphic (CommData.AlienFrameRes));
	P6014_LOG ("Comm: HailAlien frame=%p", (void *) CommData.AlienFrame);
	CommData.AlienFont = LoadFont (CommData.AlienFontRes);
	P6014_LOG ("Comm: HailAlien font=%p", (void *) CommData.AlienFont);
	CommData.AlienColorMap = CaptureColorMap (
			LoadColorMap (CommData.AlienColorMapRes));
	P6014_LOG ("Comm: HailAlien cmap=%p", (void *) CommData.AlienColorMap);
	if (CommData.AltRes.AlienSongRes)
		SongRef = LoadMusic (CommData.AltRes.AlienSongRes);
	if (SongRef)
		CommData.AlienSong = SongRef;
	else
		CommData.AlienSong = LoadMusic (CommData.AlienSongRes);

  if (CommData.ConversationPhrases == NULL) // could be initialized by conversation manager
	  CommData.ConversationPhrases = CaptureStringTable (
	  		LoadStringTable (CommData.ConversationPhrasesRes));

	/* Harness evidence: the content resources this conversation is built from.
	 * The engine log rotates at 16 KB, so the file list is not reliable for
	 * every race; this line is (it goes to the unbuffered debug log). */
	P6014_LOG ("Comm: content frame=%s font=%s cmap=%s phrases=%s music=%s",
			CommData.AlienFrameRes ? CommData.AlienFrameRes : "-",
			CommData.AlienFontRes ? CommData.AlienFontRes : "-",
			CommData.AlienColorMapRes ? CommData.AlienColorMapRes : "-",
			CommData.ConversationPhrasesRes ? CommData.ConversationPhrasesRes : "-",
			CommData.AlienSongRes ? CommData.AlienSongRes : "-");
	P6014_LOG ("Comm: HailAlien phrases=%p music=%p", (void *) CommData.ConversationPhrases,
			(void *) CommData.AlienSong);

		TFB_SeedRandom(tmpseed);
	
	
	last_page_presentation = NULL;
	SubtitleText.baseline = CommData.AlienTextBaseline;
	SubtitleText.align = CommData.AlienTextAlign;


	ES.phrase_buf[0] = '\0';

	SetContext (SpaceContext);
	OldFont = SetContextFont (PlayerFont);

	{
		RECT r;

		AnimContext = CreateContext ("AnimContext");
		SetContext (AnimContext);
		SetContextFGFrame (Screen);
		GetFrameRect (CommData.AlienFrame, &r);
		r.extent.width = SIS_SCREEN_WIDTH;
		CommWndRect.corner.x = SIS_ORG_X; // JMS_GFX: Added these lines because of the 
		CommWndRect.corner.y = SIS_ORG_Y; // changed init of CommWndRect in the beginning of comm.c
		CommWndRect.extent = r.extent;
		
		SetTransitionSource (NULL);
		BatchGraphics ();
		if (LOBYTE (GLOBAL (CurrentActivity)) == WON_LAST_BATTLE)
		{
			r.corner = CommWndRect.corner;
			SetContextClipRect (&r);
		}
		else
		{
			r.corner.x = SIS_ORG_X;
			r.corner.y = SIS_ORG_Y;
			SetContextClipRect (&r);
			CommWndRect.corner = r.corner;

			DrawSISFrame ();
			// TODO: find a better way to do this, perhaps set the titles
			// forward from callers.
			if (GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA) == (BYTE)~0
					&& GET_GAME_STATE (STARBASE_AVAILABLE))
			{	// Talking to allied Starbase
				DrawSISMessage (GAME_STRING (STARBASE_STRING_BASE + 1));
						// "Starbase Commander"
				DrawSISTitle (GAME_STRING (STARBASE_STRING_BASE + 0));
						// "Starbase"
			}
			else
			{	// Default titles: star name + planet name
				DrawSISMessage (NULL);
				DrawSISTitle (GLOBAL_SIS (PlanetName));
			}
		}

		DrawSISComWindow ();
	}


	LastActivity |= CHECK_LOAD; /* prevent spurious input */
	P6014_LOG ("Comm: HailAlien -> init_encounter_func ptr=%p",
			(void *) CommData.init_encounter_func);
	(*CommData.init_encounter_func) ();
	P6014_LOG ("Comm: HailAlien <- init_encounter_func");
	DoInput (&ES, FALSE);
	P6014_LOG ("Comm: HailAlien <- DoInput");
	if (!(GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD)))
		(*CommData.post_encounter_func) ();
	(*CommData.uninit_encounter_func) ();

	SetContext (SpaceContext);
	SetContextFont (OldFont);

  if (CommData.ConversationPhrases != NULL)
  	DestroyStringTable (ReleaseStringTable (CommData.ConversationPhrases));
	DestroyMusic (CommData.AlienSong);
	DestroyColorMap (ReleaseColorMap (CommData.AlienColorMap));
	DestroyFont (CommData.AlienFont);
	DestroyDrawable (ReleaseDrawable (CommData.AlienFrame));

	DestroyFont (PlayerFont);
	DestroyFont (ComputerFont);

	// Some support code tests either of these to see if the
	// game is currently in comm or encounter
	CommData.ConversationPhrasesRes = 0;
	CommData.ConversationPhrases = 0;
	pCurInputState = 0;
}

BOOLEAN
DebugPlayConversation (const char *bytecodeFile, BOOLEAN sandbox)
{
	LOCDATA *loc;
	LOCDATA savedComm;
	ACTIVITY savedLastActivity;
	BYTE savedBattleSegue;
	BYTE savedFlagsAndData;
	MENU_SOUND_FLAGS savedSound0, savedSound1;

	if (pCurInputState != NULL || CommData.ConversationPhrasesRes != 0)
	{
		P6014_LOG ("Comm: DebugPlayConversation refused: comm active");
		questmarkDebugSetError ("a conversation is already active");
		return FALSE;
	}
	loc = init_questmark_debug_conversation (bytecodeFile, sandbox);
	if (loc == NULL)
	{
		P6014_LOG ("Comm: DebugPlayConversation failed to load '%s'",
				bytecodeFile != NULL ? bytecodeFile : "(null)");
		return FALSE;
	}

	savedComm = CommData;
	savedLastActivity = LastActivity;
	savedBattleSegue = GET_GAME_STATE (BATTLE_SEGUE);
	savedFlagsAndData = GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA);
	GetMenuSounds (&savedSound0, &savedSound1);

	P6014_LOG ("Comm: DebugPlayConversation start '%s' [%s]",
			bytecodeFile, sandbox ? "sandbox" : "LIVE");
	CommData = *loc;
	HailAlien ();
	P6014_LOG ("Comm: DebugPlayConversation done");

	/* Debug playback must not leave encounter/battle state behind. */
	CommData = savedComm;
	LastActivity = savedLastActivity;
	SET_GAME_STATE (BATTLE_SEGUE, savedBattleSegue);
	SET_GAME_STATE (GLOBAL_FLAGS_AND_DATA, savedFlagsAndData);
	/* or flying keeps the beeps of the choices */
	SetMenuSounds (savedSound0, savedSound1);
	P6014_SCREEN (P6014_SCREEN_SOLARSYS);
	return TRUE;
}

void
SetCommIntroMode (CommIntroMode newMode, TimeCount howLong)
{
	curIntroMode = newMode;
	fadeTime = howLong;
}

COUNT
InitCommunication (CONVERSATION which_comm)
{
	COUNT status;
	LOCDATA *LocDataPtr;

#ifdef DEBUG
	if (disableInteractivity)
		return 0;
#endif
	P6014_LOG ("Comm: InitCommunication conv=%d", (int) which_comm);
	P6014_SCREEN (P6014_SCREEN_COMM);
	

	if (LastActivity & CHECK_LOAD)
	{
		LastActivity &= ~CHECK_LOAD;
		if (which_comm != COMMANDER_CONVERSATION)
		{
			if (LOBYTE (LastActivity) == 0)
			{
				DrawSISFrame ();
			}
			else
			{
				ClearSISRect (DRAW_SIS_DISPLAY);
				RepairSISBorder ();
			}
			DrawSISMessage (NULL);
			if (LOBYTE (GLOBAL (CurrentActivity)) == IN_HYPERSPACE)
				DrawHyperCoords (GLOBAL (ShipStamp.origin));
			else if (GLOBAL (ip_planet) == 0)
				DrawHyperCoords (CurStarDescPtr->star_pt);
			else
				DrawSISTitle (GLOBAL_SIS (PlanetName));
		}
	}


	if (which_comm == TRANSPORT_CONVERSATION)
	{
		status = TRANSPORT_SHIP;
		which_comm = TRANSPORT_CONVERSATION;
	}
	else
	{
		if (which_comm == YEHAT_REBEL_CONVERSATION)
		{
			status = YEHAT_REBEL_SHIP;
			which_comm = YEHAT_CONVERSATION;
		}
		else
		{
			COUNT commToShip[] = {
				RACE_SHIP_FOR_COMM
			};
			status = commToShip[which_comm];
			if (status >= YEHAT_REBEL_SHIP) {
				/* conversation exception, set to self */
				status = YEHAT_REBEL_SHIP;
			}
		}
		/* Test harness ("comm <race>"): skip the battle set-up. It is not
		 * needed to hail and, with a forced alliance, BuildBattle can spin. */
		if (!p6014_control_force_hail ())
			ActivateStarShip (status, SPHERE_TRACKING);

		// JMS: This initializes computer controlled battle group for melee.
		// JMS: Removed the if condition so battle groups are inited for every race.
		//
		/*if (which_comm == ORZ_CONVERSATION
				|| (which_comm == TALKING_PET_CONVERSATION
				&& (!GET_GAME_STATE (TALKING_PET_ON_SHIP)
				|| LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE))
				|| (which_comm != SYREEN_CONVERSATION
				))//&& (ActivateStarShip (status, CHECK_ALLIANCE) & BAD_GUY)))*/
		if (!p6014_control_force_hail ())
			BuildBattle (NPC_PLAYER_NUM);
	}

	P6014_LOG ("Comm: init_race start conv=%d status=%d",
			(int) (status != YEHAT_REBEL_SHIP ? which_comm
					: YEHAT_REBEL_CONVERSATION), (int) status);
	LocDataPtr = init_race ( status != YEHAT_REBEL_SHIP ? which_comm : YEHAT_REBEL_CONVERSATION);
	P6014_LOG ("Comm: init_race done ptr=%p", (void *) LocDataPtr);
	P6014_LOG ("Comm: init_race -> %p", (void *) LocDataPtr);
	if (LocDataPtr)
	{	// We make a copy here
		CommData = *LocDataPtr;
	}

	/* Test harness ("comm <race>"): some race init functions arm the
	 * attack segue even when hailing, which would stop at InitEncounter's
	 * CONVERSE/ATTACK menu instead of reaching the conversation. */
	if (p6014_control_force_hail ())
		SET_GAME_STATE (BATTLE_SEGUE, 0);

	if (GET_GAME_STATE (BATTLE_SEGUE) == 0)
	{
		// Not offered the chance to attack.
		status = HAIL;
	}
	else if ((status = InitEncounter ()) == HAIL && LocDataPtr)
	{
		// The player chose to talk.
		SET_GAME_STATE (BATTLE_SEGUE, 0);
	}
	else
	{
		// The player chose to attack.
		status = ATTACK;
		SET_GAME_STATE (BATTLE_SEGUE, 1);
	}

	/* Test harness ("comm <race>"): talk to hostile races too. Their normal
	 * path is the attack segue above, which leaves no conversation to test. */
	if (status != HAIL && p6014_control_force_hail ())
	{
		status = HAIL;
		SET_GAME_STATE (BATTLE_SEGUE, 0);
	}

	if (status == HAIL)
	{
		P6014_LOG ("Comm: HailAlien begin race=%d", (int) status);
		HailAlien ();
		P6014_LOG ("Comm: HailAlien done");
	}
	else if (LocDataPtr)
	{	// only when comm initied successfully
		if (!(GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD)))
			(*CommData.post_encounter_func) (); // process states

		(*CommData.uninit_encounter_func) (); // cleanup
	}

	status = 0;
	if (!(GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD)))
	{
		// The Sa-Matra battle is skipped when Cyborg is enabled.
		// Most likely because the Cyborg is too dumb to know what
		// to do in this battle.
		if (LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE
				&& (GLOBAL (glob_flags) & CYBORG_ENABLED))
			ReinitQueue (&GLOBAL (npc_built_ship_q));

		// Clear the location flags
		SET_GAME_STATE (GLOBAL_FLAGS_AND_DATA, 0);
		status = (GET_GAME_STATE (BATTLE_SEGUE) && GetHeadLink (&GLOBAL (npc_built_ship_q)));
		if (status)
		{
			// Start combat
			BuildBattle (RPG_PLAYER_NUM);
			EncounterBattle ();
		}
		else
		{
			SET_GAME_STATE (BATTLE_SEGUE, 0);
		}
	}

	UninitEncounter ();

	return (status);
}

void
RaceCommunication (void)
{
	COUNT i, status;
	HSHIPFRAG hStarShip;
	SHIP_FRAGMENT *FragPtr;
	HENCOUNTER hEncounter = 0;
	CONVERSATION RaceComm[] =
	{
		RACE_COMMUNICATION
	};

	if (LOBYTE (GLOBAL (CurrentActivity)) == IN_LAST_BATTLE)
	{
		/* Going into talking pet conversation */
		ReinitQueue (&GLOBAL (npc_built_ship_q));
		CloneShipFragment (SAMATRA_SHIP, &GLOBAL (npc_built_ship_q), 0);
		InitCommunication (INVALID_CONVERSATION); // JMS: Quick fix after removing talking_pet_conversation enum.
		if (!(GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD))
				&& GLOBAL_SIS (CrewEnlisted) != (COUNT)~0)
		{
			GLOBAL (CurrentActivity) = WON_LAST_BATTLE;
		}
		return;
	}
	else if (NextActivity & CHECK_LOAD)
	{
		BYTE ec;

		ec = GET_GAME_STATE (ESCAPE_COUNTER);

		if (GET_GAME_STATE (FOUND_PLUTO_SPATHI) == 1)
			InitCommunication (SPATHI_CONVERSATION);
		else if (GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA) == 0)
			InitCommunication (INVALID_CONVERSATION);  // JMS: Quick fix after removing talking_pet_conversation enum.
		else if (GET_GAME_STATE (GLOBAL_FLAGS_AND_DATA) &
				((1 << 4) | (1 << 5)))
			// Communicate with the Ilwrath using a Hyperwave Broadcaster.
			InitCommunication (ILWRATH_CONVERSATION);
		else
			InitCommunication (CHMMR_CONVERSATION);
		if (GLOBAL_SIS (CrewEnlisted) != (COUNT)~0)
		{
			NextActivity = GLOBAL (CurrentActivity) & ~START_ENCOUNTER;
			if (LOBYTE (NextActivity) == IN_INTERPLANETARY)
				NextActivity |= START_INTERPLANETARY;
			GLOBAL (CurrentActivity) |= CHECK_LOAD; /* fake a load game */
		}

		SET_GAME_STATE (ESCAPE_COUNTER, ec);
		return;
	}
	else if (LOBYTE (GLOBAL (CurrentActivity)) == IN_HYPERSPACE)
	{
		ReinitQueue (&GLOBAL (npc_built_ship_q));
		if (GET_GAME_STATE (ARILOU_SPACE_SIDE) >= 2)
		{
			InitCommunication (ARILOU_CONVERSATION);
			return;
		}
		else
		{
			/* Encounter with a black globe in HS, prepare enemy ship list */
			COUNT NumShips;
			ENCOUNTER *EncounterPtr;

			// The encounter globe that the flagship collided with is moved
			// to the head of the queue in hyper.c:cleanup_hyperspace()
			hEncounter = GetHeadEncounter ();
			LockEncounter (hEncounter, &EncounterPtr);

			NumShips = LONIBBLE (EncounterPtr->SD.Index);
			for (i = 0; i < NumShips; ++i)
			{
				CloneShipFragment (EncounterPtr->SD.Type,
						&GLOBAL (npc_built_ship_q),
						EncounterPtr->ShipList[i].crew_level);
			}

			// XXX: Bug: CurStarDescPtr was abused to point within
			//    an ENCOUNTER struct, which is immediately unlocked
			//CurStarDescPtr = (STAR_DESC*)&EncounterPtr->SD;
			UnlockEncounter (hEncounter);
		}
	}

	// First ship in the npc queue defines which alien race
	// the player will be talking to
	hStarShip = GetHeadLink (&GLOBAL (npc_built_ship_q));
	FragPtr = LockShipFrag (&GLOBAL (npc_built_ship_q), hStarShip);
	i = FragPtr->race_id;
	UnlockShipFrag (&GLOBAL (npc_built_ship_q), hStarShip);

	status = InitCommunication (RaceComm[i]);

	if (GLOBAL (CurrentActivity) & (CHECK_ABORT | CHECK_LOAD))
		return;

	// JMS: What the heck is this supposed to do???
	// Commented this one out so the chmmr battlegroups don't vanish after encounter in interplanetary.
	// ...I think this has something to do with the fact that when sun device is used, the communication
	// routine creates a fake "Chmmr ship" which the player is actually talking to. I'm not sure though.
	//
	//if (i == CHMMR_SHIP)
	//	ReinitQueue (&GLOBAL (npc_built_ship_q));

	if (LOBYTE (GLOBAL (CurrentActivity)) == IN_INTERPLANETARY)
	{
		/* if used destruct code in interplanetary */
		if (i == SLYLANDRO_SHIP && status == 0)
			ReinitQueue (&GLOBAL (npc_built_ship_q));
	}
	else if (hEncounter)
	{
		/* Update HSpace encounter info, ships lefts, etc. */
		BYTE i, NumShips;
		ENCOUNTER *EncounterPtr;

		LockEncounter (hEncounter, &EncounterPtr);

		NumShips = (BYTE)CountLinks (&GLOBAL (npc_built_ship_q));
		EncounterPtr->SD.Index = MAKE_BYTE (NumShips,
				HINIBBLE (EncounterPtr->SD.Index));
		
		// JMS: This condition makes it so that freight transport ships do not disappear upon encountering in hyperspace.
		if(FragPtr->race_id != TRANSPORT_SHIP)
			EncounterPtr->SD.Index |= ENCOUNTER_REFORMING;
		
		if (status == 0)
			EncounterPtr->SD.Index |= ONE_SHOT_ENCOUNTER;

		for (i = 0; i < NumShips; ++i)
		{
			HSHIPFRAG hStarShip;
			SHIP_FRAGMENT *FragPtr;
			BRIEF_SHIP_INFO *BSIPtr;

			hStarShip = GetStarShipFromIndex (&GLOBAL (npc_built_ship_q), i);
			FragPtr = LockShipFrag (&GLOBAL (npc_built_ship_q), hStarShip);
			BSIPtr = &EncounterPtr->ShipList[i];
			BSIPtr->race_id = FragPtr->race_id;
			BSIPtr->crew_level = FragPtr->crew_level;
			BSIPtr->max_crew = FragPtr->max_crew;
			BSIPtr->max_energy = FragPtr->max_energy;
			UnlockShipFrag (&GLOBAL (npc_built_ship_q), hStarShip);
		}
		
		UnlockEncounter (hEncounter);
		ReinitQueue (&GLOBAL (npc_built_ship_q));
	}
}

static void
RedrawSubtitles (void)
{
	TEXT t;

	if (!optSubtitles)
		return;

	if (SubtitleText.pStr)
	{
		t = SubtitleText;
		add_text (1, &t);
	}
}

static void
ClearSubtitles (void)
{
	clear_subtitles = TRUE;
	last_subtitle = NULL;
	last_page_presentation = NULL;
	SubtitleText.pStr = NULL;
	SubtitleText.CharCount = 0;
}

static void
CheckSubtitles (void)
{
	const UNICODE *pStr;
	const void *page_pres;
	BOOLEAN pres_changed;

	pStr = GetTrackSubtitle ();
	page_pres = GetTrackSubtitleData ();
	pres_changed = (page_pres != last_page_presentation);
	if (pres_changed)
	{
		BOOLEAN shell_changed = FALSE;

		if (page_pres != NULL)
			shell_changed = questmarkApplyPagePresentation (page_pres);
		last_page_presentation = page_pres;
		if (shell_changed)
		{
			CONTEXT old_context;
			RECT clear_rect;

			old_context = SetContext (AnimContext);
			GetContextClipRect (&clear_rect);
			clear_rect.corner.x = clear_rect.corner.y = 0;
			SetContextForeGroundColor (BLACK_COLOR);
			DrawFilledRectangle (&clear_rect);
			SetColorMap (GetColorMapAddress (CommData.AlienColorMap));
			InitCommAnimations ();
			SetContext (old_context);
		}
	}

	if (pStr != SubtitleText.pStr || pres_changed)
	{	// Subtitles changed
		clear_subtitles = TRUE;
		// Baseline may be updated by the ZFP or a page's presentation
		SubtitleText.baseline = CommData.AlienTextBaseline;
		SubtitleText.align = CommData.AlienTextAlign;
		if (pStr != SubtitleText.pStr)
		{
			SubtitleText.pStr = pStr;
			// may have been cleared too
			if (pStr)
				SubtitleText.CharCount = (COUNT)~0;
			else
				SubtitleText.CharCount = 0;
		}
	}
}

void
EnableTalkingAnim (BOOLEAN enable)
{
	if (enable)
		CommData.AlienTalkDesc.AnimFlags &= ~PAUSE_TALKING;
	else
		CommData.AlienTalkDesc.AnimFlags |= PAUSE_TALKING;
}


/*
 * MegaMod's subtitle-locked talking animation is not part of the p6014 comm
 * engine; provide a no-op for the shared conversation callers.
 */
void
BlockTalkingAnim (COUNT trackStart, COUNT trackEnd)
{
	(void)trackStart;
	(void)trackEnd;
}


/*
 * Custom per-sentence text baselines (MegaMod feature used by the Syreen comm
 * module). p6014's comm.c predates it; keep the API so shared comm modules
 * link. The list is maintained but not yet applied to sentence baselines.
 */
typedef struct custom_baseline
{
	COUNT index;
	POINT baseline;
	TEXT_ALIGN align;
	struct custom_baseline *next;
} CUSTOM_BASELINE;

static CUSTOM_BASELINE *head_node;
static CUSTOM_BASELINE *cur_node;

void
SetCustomBaseLine (COUNT sentence, POINT bl, TEXT_ALIGN align)
{
	CUSTOM_BASELINE *cur, *sPtr;

	cur = HCalloc (sizeof (*cur));
	cur->index = sentence;
	cur->baseline.x = RES_SCALE (bl.x);
	cur->baseline.y = RES_SCALE (bl.y);
	cur->align = align;

	if (head_node == NULL)
		head_node = cur;
	else
	{
		sPtr = head_node;
		while (sPtr->next != NULL)
			sPtr = sPtr->next;
		sPtr->next = cur;
	}
}

void
FlushCustomBaseLine (void)
{
	CUSTOM_BASELINE *cur, *next;

	if (head_node == NULL)
		return;

	cur = head_node;
	while (cur != NULL)
	{
		next = cur->next;
		HFree (cur);
		cur = next;
	}
	head_node = NULL;
	cur_node = NULL;
}


/* MegaMod helper used by comm modules to repaint the SIS comm window. */
void
RedrawSISComWindow (void)
{
	DrawSISComWindow ();
}


/* MegaMod comm darkening (used by Syreen comm); no-op in the p6014 engine. */
void
SetCommDarkMode (BOOLEAN dark)
{
	(void)dark;
}


/* MegaMod comm animation/subtitle tick; p6014's comm loop updates these itself. */
void
UpdateDuty (BOOLEAN talk)
{
	(void)talk;
}


/* MegaMod alternate-resource flags (per-conversation alt art/music). */
BYTE altResFlags = 0;


/* MegaMod comm-window lock flag (used by shared comm modules). */
BOOLEAN cwLock = FALSE;
