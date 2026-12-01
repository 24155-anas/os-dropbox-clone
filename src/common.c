#include "common.h"

const char *status_line(Status s)
{
    switch (s) {
        case ST_OK:       return "OK";
        case ST_EXISTS:   return "ERR EXISTS";
        case ST_NOTFOUND: return "ERR NOTFOUND";
        case ST_QUOTA:    return "ERR QUOTA";
        case ST_SIZE:     return "ERR SIZE";
        case ST_AUTH:     return "ERR AUTH";
        case ST_NOAUTH:   return "ERR NOAUTH";
        case ST_BADCMD:   return "ERR BADCMD";
        case ST_IO:       return "ERR IO";
        case ST_ABORTED:  return "ERR SHUTDOWN";
    }
    return "ERR BADCMD";   /* unreachable; keeps -Werror happy and is safe */
}
