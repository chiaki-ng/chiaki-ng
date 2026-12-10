#import <AppKit/AppKit.h>

#include <stdbool.h>
#include <string.h>

// The screen with this name, as Qt names it, or the main screen when none has it
bool chiaki_mac_display_supports_hdr(const char *screen_name)
{
	@autoreleasepool {
		NSScreen *chosen = [NSScreen mainScreen];
		for(NSScreen *screen in [NSScreen screens])
		{
			if(screen_name && strcmp([[screen localizedName] UTF8String], screen_name) == 0)
			{
				chosen = screen;
				break;
			}
		}
		return chosen && [chosen maximumPotentialExtendedDynamicRangeColorComponentValue] > 1.0;
	}
}
