/***************************************************************************
 *
 *   netmon2 — monitor channel sync for BCM4389c1, fw 20.101.91
 *
 *   This file is part of netmon2.
 *
 *   netmon2 is free software: you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation, either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   netmon2 is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with netmon2. If not, see <http://www.gnu.org/licenses/>.
 *
 **************************************************************************/

/*
 * Channel switching for the native monitor path.
 *
 *   patch site : 0x286888, inside wlc$wlc_doiovar_patch, at the
 *                "bl wlc_monitor_phy_cal" that follows a chanspec change.
 *                r0 = struct wlc_monitor_info *mi.
 *
 *   The stub copies wlc->chanspec into mi->chanspec and then runs the original
 *   vendor calibration. Without it the radio is retuned but mi keeps the old
 *   chanspec, and the monitor keeps listening on the previous channel.
 *
 *   wlc_set_chanspec (0x2858D8) itself is NOT touched.
 */

#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <patcher.h>

#define A_WLC_MONITOR_PHY_CAL   0x00125BB4u

__attribute__((naked))
void
netmon2_chan_stub(void)
{
	asm(
		"push  {r4, lr}\n"
		"mov   r4, r0\n"            /* r0 = mi                           */
		"ldr   r3, [r4]\n"          /* mi->wlc                           */
		"ldrh  r3, [r3, #0x23a]\n"  /* wlc->chanspec                     */
		"strh  r3, [r4, #0x18]\n"   /* mi->chanspec = wlc->chanspec       */
		"bl    %c0\n"
		"pop   {r4, pc}\n"
		: : "i"(A_WLC_MONITOR_PHY_CAL));
}

__attribute__((at(0x286888, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
BLPatch(netmon2_chan, netmon2_chan_stub);
