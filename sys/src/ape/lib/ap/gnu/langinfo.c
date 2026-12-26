/*
 * nl_langinfo (POSIX) for APE's one locale, C, with Plan 9's character
 * set, UTF-8 (langinfo.h).
 */
#include <langinfo.h>

/* ABDAY_1 to ERA_T_FMT, in the header's order */
static char *timestr[] = {
	"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat",
	"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday",
	"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
	"January", "February", "March", "April", "May", "June", "July", "August",
	"September", "October", "November", "December",
	"AM", "PM", "%a %b %e %H:%M:%S %Y", "%m/%d/%y", "%H:%M:%S", "%I:%M:%S %p",
	"", "", "", "", "",
};

char*
nl_langinfo(nl_item item)
{
	if(item >= ABDAY_1 && item <= ERA_T_FMT)
		return timestr[item-ABDAY_1];
	switch(item){
	case CODESET:	return "UTF-8";
	case RADIXCHAR:	return ".";
	case CRNCYSTR:	return "-";
	case YESEXPR:	return "^[yY]";
	case NOEXPR:	return "^[nN]";
	}
	return "";
}
