/*
 * Modified version of Easy Flash III USB Transfer Utilities v1.93 by Tom-Cat
 * Uses serial port instead of ftdi
 * Added interleave for turbo image write
 * Added SD card commands p[ut], g[et] and d[ir] sd|sdr for Kung Fu Flash 2 and
 * host:port (TCP) instead of a serial port, e.g. for the KFF2 emulation in VICE
*/

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>

// EF3USB_DEBUG=1 prints each step to stderr (to find where it hangs)
static void dbg(const char * step)
{
    static int on = -1;
    if (on < 0)
    {
        on = getenv("EF3USB_DEBUG") != NULL;
    }
    if (on)
    {
        fprintf(stderr, "[%s]\n", step);
        fflush(stderr);
    }
}

#include <time.h>
#include <stdlib.h>
#include <stdint.h>

#ifndef _WIN32
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <glob.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

int serial;

static void port_close(void)
{
    close(serial);
    serial = -1;
}

static int port_open(const char * device)
{
    while (1)
    {
        serial = open(device, O_RDWR);
        if (serial != -1 || errno != EINTR)
        {
            break;
        }
    }

    if (serial == -1)
    {
        fprintf(stderr, "can't open serial port %s\n", device);
        return 1;
    }

    if (isatty(serial) == 0)
    {
        fprintf(stderr, "not a serial port %s\n", device);
        port_close();
        return 1;
    }

    struct termios tio = {};
    if(tcgetattr(serial, &tio) != -1)
    {
        tio.c_iflag &= ~(IGNBRK|BRKINT|ICRNL|INLCR|     // Turn off input processing
                         IGNCR|PARMRK|INPCK|ISTRIP|
                         IXON|IXOFF|IXANY);

        tio.c_oflag &= ~OPOST;                          // Turn off output processing

        tio.c_lflag &= ~(ECHO|ECHONL|ICANON|            // Raw mode
                         IEXTEN|ISIG);

        tio.c_cflag &= ~(CSIZE|PARENB|CRTSCTS|HUPCL);   // 8n1, no hardware flow control
        tio.c_cflag |= CS8|CSTOPB|CREAD|CLOCAL;

        tio.c_cc[VMIN] = 1;
        tio.c_cc[VTIME] = 0;                            // No timeout

        if(cfsetospeed(&tio, B115200) != -1 &&          // 115200 baud
           cfsetispeed(&tio, B115200) != -1)
        {
            if(tcsetattr(serial, TCSANOW, &tio) != -1)
            {
                usleep(10000);  // Work-around for USB serial port drivers
                tcflush(serial, TCIOFLUSH);
                return 0;
            }
        }
    }

    fprintf(stderr, "can't change settings on serial port %s\n", device);
    port_close();
    return 1;
}


static int port_read(unsigned char * buf, size_t len)
{
    int total_bytes_read = 0;
    unsigned char *buffer_location = buf;

    while (total_bytes_read < len)
    {
        int bytes_read = read(serial, buffer_location, len - total_bytes_read);
        if (bytes_read > 0)
        {
            total_bytes_read += bytes_read;
            buffer_location += bytes_read;
        }
        else if (bytes_read != -1 || errno != EINTR)
        {
            break;
        }
    }

    return total_bytes_read;
}

static int port_write(unsigned char * buf, size_t len)
{
    int total_bytes_written = 0;
    const unsigned char *buffer_location = buf;

    while (total_bytes_written < len)
    {
        int bytes_written = write(serial, buffer_location, len - total_bytes_written);
        if (bytes_written > 0)
        {
            total_bytes_written += bytes_written;
            buffer_location += bytes_written;
        }
        else if (bytes_written != -1 || errno != EINTR)
        {
            break;
        }
    }

    return total_bytes_written;
}
static void port_write_timeout(int ms)
{
    (void)ms;   // USB serial on Linux/macOS: writes do not block for long
}

// Data there within ms? (1 = yes)
static int port_wait(int ms)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(serial, &set);
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    return select(serial + 1, &set, NULL, NULL, &tv) > 0;
}
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

HANDLE serial;

static void port_close(void)
{
    CloseHandle(serial);
    serial = INVALID_HANDLE_VALUE;
}

static int port_open(const char * port)
{
    char filename[10];
    snprintf(filename, sizeof(filename), "\\\\.\\%s", port);

    dbg("CreateFile");
    if ((serial = CreateFile(filename, GENERIC_READ|GENERIC_WRITE,
        0,              // exclusive access
        NULL,           // no security attrs
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        NULL)) == INVALID_HANDLE_VALUE)
    {
        fprintf(stderr, "can't open serial port %s\n", port);
        return 1;
    }

    DCB dcb = {0};
    dcb.DCBlength = sizeof(dcb);
    dbg("GetCommState");
    if (!GetCommState(serial, &dcb))
    {
        fprintf(stderr, "can't get settings for serial port %s\n", port);
        port_close();
        return 1;
    }

    dcb.BaudRate            = CBR_115200;
    dcb.StopBits            = ONESTOPBIT;
    dcb.ByteSize            = 8;
    dcb.Parity              = NOPARITY;
    dcb.fParity             = 0;
    dcb.fOutxCtsFlow        = 0;
    dcb.fOutxDsrFlow        = 0;
    dcb.fDsrSensitivity     = 0;
    dcb.fTXContinueOnXoff   = TRUE;
    dcb.fOutX               = 0;
    dcb.fInX                = 0;
    dcb.fNull               = 0;
    dcb.fErrorChar          = 0;
    dcb.fAbortOnError       = 0;
    dcb.fRtsControl         = RTS_CONTROL_DISABLE;
    dcb.fDtrControl         = DTR_CONTROL_DISABLE;
    dbg("SetCommState");
    if (!SetCommState(serial, &dcb))
    {
        fprintf(stderr, "can't change settings on serial port %s\n", port);
        port_close();
        return 1;
    }

    COMMTIMEOUTS commTimeOuts = {0};
    SetCommTimeouts(serial, &commTimeOuts);

    dbg("FlushFileBuffers");
    FlushFileBuffers(serial);
    dbg("PurgeComm");
    PurgeComm(serial, PURGE_TXABORT|PURGE_RXABORT|PURGE_TXCLEAR|PURGE_RXCLEAR);

    COMSTAT comStat;
    DWORD dwErrorFlags;
    ClearCommError(serial, &dwErrorFlags, &comStat);
    dbg("port open");
    return 0;
}

static int port_read(unsigned char * buf, size_t len)
{
    int total_bytes_read = 0;
    unsigned char *buffer_location = buf;

    while (total_bytes_read < len)
    {
        DWORD bytes_read;
        if (ReadFile(serial, buffer_location, len - total_bytes_read, &bytes_read, NULL))
        {
            total_bytes_read += bytes_read;
            buffer_location += bytes_read;
        }
        else
        {
            break;
        }
    }

    return total_bytes_read;
}

static int port_write(unsigned char * buf, size_t len)
{
    int total_bytes_written = 0;
    const unsigned char *buffer_location = buf;

    while (total_bytes_written < len)
    {
        DWORD bytes_written;
        if (WriteFile(serial, buffer_location, len - total_bytes_written, &bytes_written, NULL) &&
            bytes_written)
        {
            total_bytes_written += bytes_written;
            buffer_location += bytes_written;
        }
        else
        {
            break;
        }
    }

    return total_bytes_written;
}
// SD commands: writing gives up after ms, so a KFF2 that takes no data does
// not hang ef3usb (the C64 transfers keep the blocking writes)
static void port_write_timeout(int ms)
{
    COMMTIMEOUTS commTimeOuts = {0};
    commTimeOuts.WriteTotalTimeoutConstant = ms;
    SetCommTimeouts(serial, &commTimeOuts);
}

// Data there within ms? (1 = yes)
static int port_wait(int ms)
{
    for (int waited = 0; ; waited += 10)
    {
        COMSTAT comStat;
        DWORD dwErrorFlags;
        if (ClearCommError(serial, &dwErrorFlags, &comStat) && comStat.cbInQue)
        {
            return 1;
        }
        if (waited >= ms)
        {
            return 0;
        }
        Sleep(10);
    }
}
#endif

/*
 * TCP instead of a serial port: the port argument is host:port (anything with
 * a ':'), e.g. localhost:6464 for the KFF2 emulation in VICE.
 */
#ifndef _WIN32
typedef int sock_t;
#define BAD_SOCK        (-1)
#define closesocket     close
#else
typedef SOCKET sock_t;
#define BAD_SOCK        INVALID_SOCKET
#endif

static sock_t tcp_sock = BAD_SOCK;

static int tcp_open(const char * address)
{
    char host[256];
    const char *colon = strrchr(address, ':');
    size_t len = colon - address;
    if (len == 0 || len >= sizeof(host) || !colon[1])
    {
        fprintf(stderr, "bad address %s (host:port)\n", address);
        return 1;
    }
    memcpy(host, address, len);
    host[len] = 0;

#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        fprintf(stderr, "can't start winsock\n");
        return 1;
    }
#endif

    struct addrinfo hints = {0}, *res, *ai;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, colon + 1, &hints, &res) != 0)
    {
        fprintf(stderr, "can't resolve %s\n", address);
        return 1;
    }

    for (ai = res; ai; ai = ai->ai_next)
    {
        tcp_sock = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (tcp_sock == BAD_SOCK)
        {
            continue;
        }
        if (connect(tcp_sock, ai->ai_addr, (int)ai->ai_addrlen) == 0)
        {
            break;
        }
        closesocket(tcp_sock);
        tcp_sock = BAD_SOCK;
    }
    freeaddrinfo(res);

    if (tcp_sock == BAD_SOCK)
    {
        fprintf(stderr, "can't connect to %s\n", address);
        return 1;
    }

    int one = 1;
    setsockopt(tcp_sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
    return 0;
}

static int tcp_read(unsigned char * buf, size_t len)
{
    size_t total = 0;
    while (total < len)
    {
        int n = recv(tcp_sock, (char *)buf + total, (int)(len - total), 0);
        if (n <= 0)
        {
            break;
        }
        total += n;
    }

    return (int)total;
}

static int tcp_write(unsigned char * buf, size_t len)
{
    size_t total = 0;
    while (total < len)
    {
        int n = send(tcp_sock, (const char *)buf + total, (int)(len - total), 0);
        if (n <= 0)
        {
            break;
        }
        total += n;
    }

    return (int)total;
}

void close_serial(void)
{
    if (tcp_sock != BAD_SOCK)
    {
        closesocket(tcp_sock);
        tcp_sock = BAD_SOCK;
        return;
    }

    port_close();
}

int open_serial(const char * port)
{
    if (strchr(port, ':'))
    {
        return tcp_open(port);
    }

    return port_open(port);
}

int serial_read(unsigned char * buf, size_t len)
{
    return tcp_sock != BAD_SOCK ? tcp_read(buf, len) : port_read(buf, len);
}

int serial_write(unsigned char * buf, size_t len)
{
    return tcp_sock != BAD_SOCK ? tcp_write(buf, len) : port_write(buf, len);
}

// Data there within ms? (1 = yes)
int serial_wait(int ms)
{
    if (tcp_sock == BAD_SOCK)
    {
        return port_wait(ms);
    }

    fd_set set;
    FD_ZERO(&set);
    FD_SET(tcp_sock, &set);
    struct timeval tv = { ms / 1000, (ms % 1000) * 1000 };
    return select((int)tcp_sock + 1, &set, NULL, NULL, &tv) > 0;
}

#define DEFAULT_INTERLEAVE 6

int interleave = DEFAULT_INTERLEAVE;

int parseIL(const char * ilParam) {
	if (ilParam[1] == 'l' && ilParam[2] != 0 && ilParam[3] == 0 &&
		ilParam[2]>'0' && ilParam[2] <= '9') {
		return ilParam[2] - '0';
	}
	else {
		printf("parsing interleave failed, defaulting to %d\n", DEFAULT_INTERLEAVE);
		return DEFAULT_INTERLEAVE;
	}
}

int d81 = 0;

int nrTracks=40;

static int sectorsPerTrack[]={ 21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,
                                                           19,19,19,19,19,19,19,
                                                           18,18,18,18,18,18,
                                                           17,17,17,17,17,
                                                           17,17,17,17,17 };

static int sectorsPerTrack71[]={ 21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,
                                                           19,19,19,19,19,19,19,
                                                           18,18,18,18,18,18,
                                                           17,17,17,17,17,
                                21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,21,
                                                           19,19,19,19,19,19,19,
                                                           18,18,18,18,18,18,
                                                           17,17,17,17,17
                                                            };

char* filetypes[]={"DEL\0","SEQ\0","PRG\0","USR\0","REL\0","CBM\0"};

unsigned char c64filename[23];

int linearSector(int track, int sector)
{
int i;

        int* spt = sectorsPerTrack;
        if (nrTracks == 70)
        {
                spt = sectorsPerTrack71;
        }

        if ((track<1) || (track>nrTracks))
        {
                fprintf(stderr, " - Illegal track %d\n", track);
//		exit(-1);
                return -1;

        }

        if (!d81)
        {
                if ((sector<0) || (sector>=spt[track-1]))
                {
                        fprintf(stderr, " - Illegal sector %d for track %d (max is %d)\n", sector, track, sectorsPerTrack[track-1]);
//        		exit(-1);
                        return -1;
                }
        }
        else if (sector>39)
        {
                fprintf(stderr, " - Illegal sector %d (max is %d)\n", sector, 39);
//		exit(-1);
                return -1;
        }

        if (d81)
        {
                return (track-1)*40 + sector;
        }

        int linearSector=0;
        for (i=0;i<track-1;i++)
                linearSector+=spt[i];
        linearSector+=sector;

        return linearSector;
}

int off(int track, int sector)
{
        int tr = linearSector(track, sector);
        if (tr != -1)
        {
                return tr*256;
        }
        return -1;
}

int usednum;
unsigned char usedtr[1024];
unsigned char usedse[1024];
unsigned char * buf;
unsigned char * buf2;
unsigned char * filebuf;
unsigned char checksum;
unsigned char * bufread;
unsigned char * bufstart;
int written;
int fileptr;
unsigned char ft;
int entoff;

int sendfile()
{
        int i;

        printf(" - Len: %6d bytes. Sending file. Bytes left:", fileptr);

        bufstart[0] = ft;        // filetype
        written = serial_write(bufstart, 1);

        // filename
        written = serial_write(buf+entoff+0x05, 16);

        // filelen in 3 bytes
        bufstart[0] = (unsigned char) (fileptr&0xff);        // len lo
        bufstart[1] = (unsigned char) ((fileptr>>8)&0xff);   // len hi
        bufstart[2] = (unsigned char) ((fileptr>>16)&0xff);  // len hi hi
        written = serial_write(bufstart, 3);

        // calc checksum
        checksum = 0;
        for (i=0; i < fileptr; i++)
        {
              checksum = checksum + filebuf[i];
        }
        bufstart[0] = checksum;
        written = serial_write(bufstart, 1);

        // data
        for (i=0; i < fileptr; i++)
        {
                serial_write(filebuf+i,1);
                printf("%6d%c%c%c%c%c%c",fileptr-i,8,8,8,8,8,8);
        }
        printf("%c%c%c%c%c%c%c%c%c%c%cDone.                    \n",8,8,8,8,8,8,8,8,8,8,8);
        //written = serial_write(filebuf, fileptr);

        // get ack
        written = serial_read(bufread, 1);
        if (bufread[0] != 0xff)
        {
                printf("Error on the C64 side ... exiting...\n");
                return 1;
        }
        return 0;
}

void sendindicator(int format, int track, int sector)
{
        // send the position of the '*' on the c64 screen
        int add;
        if (format == 80)
        {
                // d81
                add = 0x0400 + (3+(sector/2))*40 + ((track-1)/2);
                unsigned char vis;
                if (track%2)
                {
                        // 1,2
                        if (sector%2)
                        {
                                vis = 0x32;
                        }
                        else
                        {
                                vis = 0x31;
                        }
                }
                else
                {
                        // 3,*
                        if (sector%2)
                        {
                                vis = 0x2a;
                        }
                        else
                        {
                                vis = 0x33;
                        }
                }
                bufstart[2] = vis;     // 1,2,3,*
        }
        else
        {
                // d64
                add = 0x0400 + (3+sector)*40 + (track-1);
                bufstart[2] = 0x2a;     // '*'
        }
        bufstart[0] = (unsigned char) (add&0xff);
        bufstart[1] = (unsigned char) ((add>>8)&0xff);
        written = serial_write(bufstart,3);        // send over the coordinates and character
        if(written != 3) {
                printf("\n\n ERROR! Sent/received size mismatch! (indicator, %d)\n", written);
        }

}

void printusage(const char * executable)
{
   printf("Usage: %s port command [file] [options]\n", executable);
   printf(" e[xecute]  file.prg|p00                   - execute prg on c64\n");
   printf(" c[opy]     file.prg|p00|d64|d81|d71       - copy files to c64\n");
   printf(" x[fer]     [p00]                          - copy files from c64\n");
   printf(" w[rite]    file.d64|d81 [il#] [verify] [kernal]\n");
   printf("                                           - write image on c64 (#: 1-9)\n");
   printf(" r[ead]     file.d64|d81 [40] [kernal]     - read image from c64\n");
   printf(" d[ir]      file.d64|d81|d71               - display dir of file and check it\n");
   printf("----------- SD card of the Kung Fu Flash 2 (launcher running): \n");
   printf(" p[ut]      file|pattern ... [sddir]       - copy files (* and ?) to the SD card\n");
   printf("            (sddir: last argument, on the SD card, created when missing)\n");
   printf(" g[et]      path [file]                    - copy file from the SD card\n");
   printf(" d[ir]      sd|sdr [dir]                   - list (sdr: with subdirs)\n");
   printf(" u[sbtest]  [KB] [chunk]                   - test the USB path from the KFF2\n");
   printf("            paths relative to the launcher directory, or /...\n");
   printf("-----------\n");
   printf(" f[ormat]   [40]                           - turbo format 1541 floppy\n");
   printf(" t[apwrite] file.tap                       - write tap file to tape\n");
   printf(" m[aketap]  file.tap                       - read tap file from tape\n");
   printf("----------- the following are to be used in EF3 menu mode: \n");
   printf(" b[urn]     file.crt                       - flash crt file to the ef3\n");
   printf(" s[end]     [file.prg]                     - send file.prg to EF3 menu\n");
   printf("                                             if no file then send ef3usb.prg\n");
   printf(" 0[test]                                   - test the usb connection\n");
#ifndef _WIN32
   printf("Example: %s /dev/ttyACM0 s\n", executable);
#else
   printf("Example: %s COM4 s\n", executable);
#endif
   printf("port can also be host:port (TCP), e.g. localhost:6464 for VICE\n");
   exit(1);
}

void startcommand(unsigned char cmd)
{
  // SYNC BYTES
  bufstart[0] = 0xB3;
  bufstart[1] = 0x68;
  bufstart[2] = 0x92;

  bufstart[3] = cmd;

  written = serial_write(bufstart, 4);         // send sync & command

  written = serial_read(bufstart, 1);          // get back ACK
}

/*
 * SD card of the Kung Fu Flash 2 (launcher running): p[ut], g[et], d[ir] sd|sdr.
 * The KFF2 firmware handles these itself (usb_files.c), the C64 is not used.
 * Paths are relative to the current directory of the launcher, or absolute
 * with a leading '/'. Numbers are little endian.
 */
/*
 * Names on the SD card are in code page 437 (FatFs of the KFF2). The PC side
 * uses UTF-8 for the output and for the arguments (Windows: the ANSI code page
 * for the arguments and local file names).
 */
static const unsigned short cp437_high[128] = {
    0x00c7, 0x00fc, 0x00e9, 0x00e2, 0x00e4, 0x00e0, 0x00e5, 0x00e7,
    0x00ea, 0x00eb, 0x00e8, 0x00ef, 0x00ee, 0x00ec, 0x00c4, 0x00c5,
    0x00c9, 0x00e6, 0x00c6, 0x00f4, 0x00f6, 0x00f2, 0x00fb, 0x00f9,
    0x00ff, 0x00d6, 0x00dc, 0x00a2, 0x00a3, 0x00a5, 0x20a7, 0x0192,
    0x00e1, 0x00ed, 0x00f3, 0x00fa, 0x00f1, 0x00d1, 0x00aa, 0x00ba,
    0x00bf, 0x2310, 0x00ac, 0x00bd, 0x00bc, 0x00a1, 0x00ab, 0x00bb,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556,
    0x2555, 0x2563, 0x2551, 0x2557, 0x255d, 0x255c, 0x255b, 0x2510,
    0x2514, 0x2534, 0x252c, 0x251c, 0x2500, 0x253c, 0x255e, 0x255f,
    0x255a, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256c, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256b,
    0x256a, 0x2518, 0x250c, 0x2588, 0x2584, 0x258c, 0x2590, 0x2580,
    0x03b1, 0x00df, 0x0393, 0x03c0, 0x03a3, 0x03c3, 0x00b5, 0x03c4,
    0x03a6, 0x0398, 0x03a9, 0x03b4, 0x221e, 0x03c6, 0x03b5, 0x2229,
    0x2261, 0x00b1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00f7, 0x2248,
    0x00b0, 0x2219, 0x00b7, 0x221a, 0x207f, 0x00b2, 0x25a0, 0x00a0,
};

static unsigned int cp437_to_ucs(unsigned char c)
{
    return c < 0x80 ? c : cp437_high[c - 0x80];
}

static unsigned char ucs_to_cp437(unsigned int u)
{
    if (u < 0x80)
    {
        return (unsigned char)u;
    }
    for (int i = 0; i < 128; i++)
    {
        if (cp437_high[i] == u)
        {
            return (unsigned char)(0x80 + i);
        }
    }
    return '?';
}

// UTF-8 of one code point into out, returns the length
static int ucs_to_utf8(unsigned int u, char * out)
{
    if (u < 0x80) { out[0] = u; return 1; }
    if (u < 0x800) { out[0] = 0xc0 | (u >> 6); out[1] = 0x80 | (u & 0x3f); return 2; }
    out[0] = 0xe0 | (u >> 12); out[1] = 0x80 | ((u >> 6) & 0x3f); out[2] = 0x80 | (u & 0x3f);
    return 3;
}

// Name from the SD card for the output (UTF-8)
static const char * sd_show(const char * cp437)
{
    static char out[256 * 3 + 1];
    char *p = out;
    for (const unsigned char *c = (const unsigned char *)cp437; *c; c++)
    {
        unsigned int u = cp437_to_ucs(*c);
        p += ucs_to_utf8(u < 0x20 ? '?' : u, p);
    }
    *p = 0;
    return out;
}

static void sd_console_utf8(void)
{
    // Nothing to set: sd_printf writes to a Windows console as UTF-16
}

// printf for lines with names (UTF-8). A Windows console gets them through
// WriteConsoleW: printf of UTF-8 with console code page 65001 repeats parts of
// the output with the old msvcrt. Redirected output stays UTF-8
static void sd_printf(const char * format, ...)
{
    char line[1200];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
#ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetConsoleMode(out, &mode))
    {
        wchar_t wide[1200];
        int n = MultiByteToWideChar(CP_UTF8, 0, line, -1, wide, 1200);
        DWORD written;
        fflush(stdout);
        if (n > 1)
        {
            WriteConsoleW(out, wide, n - 1, &written, NULL);
        }
        return;
    }
#endif
    fputs(line, stdout);
}

// Argument or local name (UTF-8; Windows: ANSI code page) to code page 437
static const char * sd_to_cp437(const char * native)
{
    static char out[512];
    size_t n = 0;
#ifdef _WIN32
    wchar_t wide[512];
    int len = MultiByteToWideChar(CP_ACP, 0, native, -1, wide, 512);
    for (int i = 0; i < len - 1 && n < sizeof(out) - 1; i++)
    {
        out[n++] = ucs_to_cp437(wide[i]);
    }
#else
    const unsigned char *c = (const unsigned char *)native;
    while (*c && n < sizeof(out) - 1)
    {
        unsigned int u = *c++;
        if (u >= 0xe0 && c[0] && c[1]) { u = ((u & 0x0f) << 12) | ((c[0] & 0x3f) << 6) | (c[1] & 0x3f); c += 2; }
        else if (u >= 0xc0 && c[0]) { u = ((u & 0x1f) << 6) | (c[0] & 0x3f); c++; }
        out[n++] = ucs_to_cp437(u);
    }
#endif
    out[n] = 0;
    return out;
}

// Local file for writing, name from the SD card (code page 437)
static FILE * sd_fopen_local(const char * cp437)
{
#ifdef _WIN32
    wchar_t wide[256];
    int n = 0;
    for (const unsigned char *c = (const unsigned char *)cp437; *c && n < 255; c++)
    {
        wide[n++] = (wchar_t)cp437_to_ucs(*c);
    }
    wide[n] = 0;
    return _wfopen(wide, L"wb");
#else
    return fopen(sd_show(cp437), "wb");
#endif
}

#define SD_BLOCK 4096

static const char * sd_errors[] = {
    "OK", "can't open", "write error", "read error", "checksum error",
    "timeout", "path too long"
};

static const char * sd_error(int status)
{
    return status < (int)(sizeof(sd_errors) / sizeof(sd_errors[0])) ?
           sd_errors[status] : "unknown error";
}

static void sd_put_u32(unsigned char * p, uint32_t value)
{
    p[0] = value; p[1] = value >> 8; p[2] = value >> 16; p[3] = value >> 24;
}

static uint32_t sd_get_u32(const unsigned char * p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int sd_start(const char * cmd)
{
    unsigned char start[12];
    memcpy(start, "EFSTART:", 8);
    memcpy(start + 8, cmd, 3);
    start[11] = 0;
    dbg("send command");
    if (serial_write(start, 12) != 12)
    {
        fprintf(stderr, "the KFF2 takes no data (launcher running? still busy with an earlier command?)\n");
        return -1;
    }
    return 0;
}

// Skip everything up to the marker A5 'KFFSD' that starts each answer (the rest
// of an earlier command that was broken off is still on its way)
static int sd_sync(void)
{
    static const unsigned char marker[6] = {0xa5, 'K', 'F', 'F', 'S', 'D'};
    unsigned int got = 0, skipped = 0;
    dbg("wait for answer");
    while (got < sizeof(marker))
    {
        unsigned char c;
        if (!serial_wait(5000) || serial_read(&c, 1) != 1)
        {
            fprintf(stderr, "no answer from the KFF2 (launcher running? firmware 2.b7 or newer?)\n");
            return -1;
        }
        got = c == marker[got] ? got + 1 : (c == marker[0] ? 1 : 0);
        skipped++;
        if (skipped == 4096)
        {
            printf(" (skipping the rest of an earlier command...)\n");
            fflush(stdout);
        }
    }

    dbg("answer there");
    if (skipped > sizeof(marker))
    {
        printf(" (%u bytes of an earlier command skipped)\n", skipped - (unsigned)sizeof(marker));
    }
    return 0;
}

static int sd_send_string(const char * str)
{
    size_t len = strlen(str);
    if (len > 255)
    {
        fprintf(stderr, "path too long: %s\n", str);
        return -1;
    }

    unsigned char l = (unsigned char)len;
    if (serial_write(&l, 1) != 1 ||
        serial_write((unsigned char *)str, len) != (int)len)
    {
        return -1;
    }

    return 0;
}

static int sd_status(const char * what)
{
    unsigned char status;
    if (serial_read(&status, 1) != 1)
    {
        fprintf(stderr, "\n%s: no answer\n", what);
        return -1;
    }
    if (status == 0x80)
    {
        printf(" - target directory created\n");
        return 0;
    }
    if (status)
    {
        fprintf(stderr, "\n%s: %s\n", what, sd_error(status));
        return -1;
    }

    return 0;
}

static int sd_put(const char * file, const char * dir)
{
    FILE *fp = fopen(file, "rb");
    if (!fp)
    {
        fprintf(stderr, "can't open %s\n", file);
        return 1;
    }

    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    const char *name = file + strlen(file);
    while (name > file && name[-1] != '/' && name[-1] != '\\' && name[-1] != ':')
    {
        name--;
    }

    printf(" - %s -> SD:%s%s%s (%ld bytes)\n", file, dir, (*dir && dir[strlen(dir)-1] != '/') ? "/" : "", name, size);

    unsigned char head[4];
    sd_put_u32(head, (uint32_t)size);
    char sd_dir_name[512];
    strcpy(sd_dir_name, sd_to_cp437(dir));
    if (sd_start("PUT") || sd_send_string(sd_dir_name) || sd_send_string(sd_to_cp437(name)) ||
        serial_write(head, 4) != 4 || sd_sync() || sd_status("open"))
    {
        fclose(fp);
        return 1;
    }

    static unsigned char block[SD_BLOCK];
    uint32_t sum = 0;
    long done = 0;
    while (done < size)
    {
        size_t n = size - done < SD_BLOCK ? size - done : SD_BLOCK;
        if (fread(block, 1, n, fp) != n)
        {
            fprintf(stderr, "\nread error %s\n", file);
            fclose(fp);
            return 1;
        }

        for (size_t i = 0; i < n; i++)
        {
            sum += block[i];
        }

        if (serial_write(block, n) != (int)n || sd_status("write"))
        {
            fclose(fp);
            return 1;
        }

        done += n;
        printf("\r   %ld / %ld", done, size);
        fflush(stdout);
    }
    fclose(fp);

    sd_put_u32(head, sum);
    if (serial_write(head, 4) != 4 || sd_status("checksum"))
    {
        return 1;
    }

    printf("\n - Done.\n");
    return 0;
}

static int sd_get(const char * path_native, const char * local)
{
    char path[512];
    strcpy(path, sd_to_cp437(path_native));
    const char *sd_name = path + strlen(path);
    while (sd_name > path && sd_name[-1] != '/')
    {
        sd_name--;
    }

    unsigned char head[4];
    if (sd_start("GET") || sd_send_string(path) || sd_sync() || sd_status("open") ||
        serial_read(head, 4) != 4)
    {
        return 1;
    }

    uint32_t size = sd_get_u32(head);
    sd_console_utf8();
    sd_printf(" - SD:%s -> %s (%u bytes)\n", path_native, local ? local : sd_show(sd_name), (unsigned)size);

    FILE *fp = local ? fopen(local, "wb") : sd_fopen_local(sd_name);
    static unsigned char block[SD_BLOCK];
    uint32_t sum = 0, done = 0;
    int failed = !fp;
    if (!fp)
    {
        fprintf(stderr, "can't create %s\n", local ? local : sd_show(sd_name));
    }

    while (done < size)
    {
        size_t n = size - done < SD_BLOCK ? size - done : SD_BLOCK;
        if (serial_read(block, n) != (int)n)
        {
            fprintf(stderr, "\nno data\n");
            if (fp) fclose(fp);
            return 1;
        }

        for (size_t i = 0; i < n; i++)
        {
            sum += block[i];
        }
        if (fp && fwrite(block, 1, n, fp) != n)
        {
            failed = 1;
        }

        unsigned char ack = failed ? 1 : 0;     // 1: the KFF2 stops sending
        serial_write(&ack, 1);
        if (failed)
        {
            fprintf(stderr, "\nwrite error\n");
            if (fp) fclose(fp);
            return 1;
        }

        done += n;
        printf("\r   %u / %u", (unsigned)done, (unsigned)size);
        fflush(stdout);
    }
    fclose(fp);

    if (serial_read(head, 4) != 4 || sd_get_u32(head) != sum)
    {
        fprintf(stderr, "\nchecksum error - the file is not complete\n");
        return 1;
    }

    printf("\n - Done.\n");
    return 0;
}

static int sd_dir(int recursive, const char * path)
{
    unsigned char flags = recursive ? 1 : 0;
    if (sd_start("DIR") || serial_write(&flags, 1) != 1 ||
        sd_send_string(sd_to_cp437(path)) || sd_sync() || sd_status("open"))
    {
        return 1;
    }

    printf(" - SD:%s%s\n\n", *path ? path : ".", recursive ? " (recursive)" : "");
    unsigned long files = 0, dirs = 0, bytes = 0;
    sd_console_utf8();
    while (1)
    {
        unsigned char type, head[4], len;
        char name[256];
        if (serial_read(&type, 1) != 1)
        {
            fprintf(stderr, "no answer\n");
            return 1;
        }
        if (type == 0xff)
        {
            break;
        }
        if (serial_read(head, 4) != 4 || serial_read(&len, 1) != 1 ||
            serial_read((unsigned char *)name, len) != len)
        {
            fprintf(stderr, "no answer\n");
            return 1;
        }
        name[len] = 0;

        if (type == 1)
        {
            sd_printf("      <DIR>  %s/\n", sd_show(name));
            dirs++;
        }
        else
        {
            uint32_t size = sd_get_u32(head);
            sd_printf("%8u KB  %s\n", (unsigned)((size + 1023) / 1024), sd_show(name));
            files++;
            bytes += size;
        }
    }

    printf("\n %lu file(s), %lu KB, %lu dir(s)\n", files, (bytes + 1023) / 1024, dirs);
    return sd_status("dir") ? 1 : 0;
}

// p, g and d sd|sdr - true if argv was one of them (result in *rc)
// Put one file or all files that match a pattern (* and ?), returns the error count
static int sd_puts_ok = 0;

static int sd_put_one(const char * file, const char * dir)
{
    int rc = sd_put(file, dir);
    if (!rc)
    {
        sd_puts_ok++;
    }
    return rc;
}

static int sd_put_pattern(const char * pattern, const char * dir, int * count)
{
    if (!strpbrk(pattern, "*?"))
    {
        (*count)++;
        return sd_put_one(pattern, dir) ? 1 : 0;
    }

    // Directory part of the pattern, the found names have none
    char path[1024];
    size_t dlen = strlen(pattern);
    while (dlen && pattern[dlen-1] != '/' && pattern[dlen-1] != '\\' && pattern[dlen-1] != ':')
    {
        dlen--;
    }

    int errors = 0, found = 0;
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            {
                continue;
            }
            snprintf(path, sizeof(path), "%.*s%s", (int)dlen, pattern, fd.cFileName);
            found++;
            (*count)++;
            errors += sd_put_one(path, dir) ? 1 : 0;
        }
        while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    glob_t g;
    if (glob(pattern, 0, NULL, &g) == 0)
    {
        for (size_t i = 0; i < g.gl_pathc; i++)
        {
            struct stat st;
            if (stat(g.gl_pathv[i], &st) || S_ISDIR(st.st_mode))
            {
                continue;
            }
            found++;
            (*count)++;
            errors += sd_put_one(g.gl_pathv[i], dir) ? 1 : 0;
        }
        globfree(&g);
    }
#endif
    (void)path;
    if (!found)
    {
        fprintf(stderr, "no file matches %s\n", pattern);
        errors++;
    }
    return errors;
}

// Start the launcher again so it shows the new files
static void sd_menu(void)
{
    if (sd_start("MNU") || sd_sync() || sd_status("menu"))
    {
        return;
    }
    printf(" - Launcher restarted\n");
}

static int sd_put_files(int argc, char * argv[]);

// p file|pattern ... [sddir]; afterwards one launcher restart
static int sd_put_args(int argc, char * argv[])
{
    int rc = sd_put_files(argc, argv);
    if (sd_puts_ok)
    {
        sd_menu();
    }
    return rc;
}

static int sd_put_files(int argc, char * argv[])
{
    // p file|pattern ... [sddir]: with more than one argument the last one is
    // the target directory on the SD card
    const char *dir = "";
    int last = argc - 1;
    if (argc > 4)
    {
        dir = argv[last];
        FILE *fp;
        if (strpbrk(dir, "*?") || (fp = fopen(dir, "rb")) != NULL)
        {
            if (!strpbrk(dir, "*?"))
            {
                fclose(fp);
            }
            fprintf(stderr, "last argument %s is a local file or pattern - give the target directory on the SD card last\n", dir);
            return 1;
        }
        last--;
    }

    int errors = 0, count = 0;
    for (int i = 3; i <= last; i++)
    {
        errors += sd_put_pattern(argv[i], dir, &count);
    }
    if (count > 1)
    {
        printf("\n %d file(s) put, %d error(s)\n", count, errors);
    }
    return errors ? 1 : 0;
}

// u[sbtest] [KB] [chunk]: measuring aid, the KFF2 sends counter words as fast
// as it can; ef3usb reads them in chunks of the given size and checks them
static int sd_usbtest(unsigned long kb, unsigned long chunk)
{
    uint32_t size = (uint32_t)kb * 1024;
    unsigned char head[4];
    sd_put_u32(head, size);
    if (chunk < 1 || chunk > 65536)
    {
        chunk = 64;
    }

    printf(" - USB test: %lu KB, read in chunks of %lu bytes\n", kb, chunk);
    if (sd_start("TST") || serial_write(head, 4) != 4 || sd_sync() || sd_status("test"))
    {
        return 1;
    }

    unsigned char *buf = malloc(size + 4);
    time_t t0 = time(NULL);
    uint32_t got = 0;
    while (got < size)
    {
        uint32_t want = size - got < chunk ? size - got : chunk;
        if (!serial_wait(3000))
        {
            printf(" no more data after %u bytes\n", (unsigned)got);
            break;
        }
        int n = serial_read(buf + got, want);
        if (n <= 0)
        {
            break;
        }
        got += n;
    }
    long secs = (long)(time(NULL) - t0);

    // Compare with the counter; after an error find the counter again
    int errors = 0;
    uint32_t pos = 0, expect = 0;
    while (pos + 4 <= got && errors < 20)
    {
        uint32_t w = sd_get_u32(buf + pos);
        if (w == expect)
        {
            pos += 4;
            expect++;
            continue;
        }

        errors++;
        printf(" error at byte %u (word %u): got %08x", (unsigned)pos, (unsigned)expect, (unsigned)w);
        // Search: the next 4 words in a row, at any byte offset ahead
        uint32_t found = 0;
        for (uint32_t p = pos + 1; p + 16 <= got && !found; p++)
        {
            uint32_t v = sd_get_u32(buf + p);
            if (v > expect - 64 && v < expect + 100000 && sd_get_u32(buf + p + 4) == v + 1 &&
                sd_get_u32(buf + p + 8) == v + 2 && sd_get_u32(buf + p + 12) == v + 3)
            {
                long diff = (long)v * 4 - (long)p;   // stream position of p
                long lost = diff - ((long)expect * 4 - (long)pos);
                printf(" -> counter %u again at byte %u: %ld byte(s) %s\n", (unsigned)v, (unsigned)p,
                       lost < 0 ? -lost : lost, lost < 0 ? "too many" : "missing");
                pos = p;
                expect = v;
                found = 1;
            }
        }
        if (!found)
        {
            printf(" -> counter not found again\n");
            break;
        }
    }

    printf(" %u of %u bytes, %d error(s), %ld s", (unsigned)got, (unsigned)size, errors, secs);
    if (secs)
    {
        printf(", %lu KB/s", (unsigned long)(got / 1024 / secs));
    }
    printf("\n");
    free(buf);
    return errors || got != size;
}


static int sd_command(int argc, char * argv[], int * rc)
{
    char cmd = argv[2][0];
    if ((cmd == 'p' || cmd == 'g' || cmd == 'd' || cmd == 'u') && tcp_sock == BAD_SOCK)
    {
        port_write_timeout(3000);
    }
    if (cmd == 'p' && argc >= 4)
    {
        *rc = sd_put_args(argc, argv);
        return 1;
    }
    if (cmd == 'u')
    {
        *rc = sd_usbtest(argc > 3 ? strtoul(argv[3], NULL, 0) : 1024,
                         argc > 4 ? strtoul(argv[4], NULL, 0) : 64);
        return 1;
    }
    if (cmd == 'g' && (argc == 4 || argc == 5))
    {
        *rc = sd_get(argv[3], argc == 5 ? argv[4] : NULL);
        return 1;
    }
    if (cmd == 'd' && (argc == 4 || argc == 5) &&
        (!strcmp(argv[3], "sd") || !strcmp(argv[3], "sdr")))
    {
        *rc = sd_dir(argv[3][2] == 'r', argc == 5 ? argv[4] : "");
        return 1;
    }
    if (cmd == 'p' || cmd == 'g')
    {
        printusage(argv[0]);
    }

    return 0;
}

int main(int argc, char *argv[])
{
  char *fname = NULL;
  FILE *fp;
  int read = 0;

  int i;
  int mode = 0;
  int mode40 = 0;
  int command = -1;

  char p00start[8] = "C64File\0";

  printf("EF3 USB Client v1.93.1 - Kung Fu Flash version (SD card, TCP)\n");
  if (argc < 3)
  {
        printusage(argv[0]);
  }

  if (open_serial(argv[1])) return 1;

  int sd_rc;
  if (sd_command(argc, argv, &sd_rc))
  {
        close_serial();
        return sd_rc;
  }
  int verify = 0;

  printf("\n");
  switch(argv[2][0])
  {
        case 'e': command = 0;
                  printf(" - EXECUTE FILE\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  break;
        case 'c': command = 1;
                  printf(" - COPY FILE(S) TO C64\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  break;
        case 'w': command = 2;
                  printf(" - WRITE IMAGE\n");
                  if (argc == 7)
                  {
                        mode = 1;
                        verify = 1;
                        interleave = parseIL(argv[4]);
                  }
                  else if (argc == 6) {
                        if(argv[4][0]=='i') {
                                interleave = parseIL(argv[4]);
                                if(argv[5][0]=='v') {
                                        verify = 1;
                                } else {
                                        mode = 1;
                                }
                        } else if(argv[4][0]=='v') {
                                verify = 1;
                                if(argv[5][0] == 'k') {
                                        mode = 1;
                                }
                        }
                  }
                  else if (argc == 5)
                  {
                        if (argv[4][0] == 'i') {
                                interleave = parseIL(argv[4]);
                        } else if (argv[4][0] == 'k')
                        {
                                mode = 1;
                        }
                        else
                        {
                                verify = 1;
                        }
                  }
                  fname = argv[3];
                  break;
        case 'r': command = 3;
                  printf(" - READ IMAGE\n");
                  if (argc == 6)
                  {
                        mode = 1;
                        mode40 = 1;
                  }
                  else if (argc == 5)
                  {
                        if (argv[4][0] == 'k')
                        {
                                mode = 1;
                        }
                        else
                        {
                                mode40 = 1;
                        }
                  }
                  fname = argv[3];
                  break;
        case 'd': command = 1;
                  printf(" - DIR\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  mode = 1;
                  break;
        case 'f': command = 6;
                  printf(" - TURBO FORMAT\n");
                  if (argc == 4)
                  {
                        if (argv[3][0] != '4')
                        {
                                printusage(argv[0]);
                        }
                        mode40 = 1;
                  }
                  break;
        case '0': command = 5;
                  printf(" - TEST USB CONNECTION\n");
                  break;
        case 'x': command = 7;
                  printf(" - COPY FILE(S) FROM C64\n");
                  if (argc == 4)
                  {
                        mode = 1;
                  }
                  break;
        case 't': command = 8;
                  printf(" - WRITE TAP FILE\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  break;
        case 'm': command = 11;
                  printf(" - READ TAP FILE\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  break;
        case 'b': command = 10;
                  printf(" - FLASH CRT FILE\n");
                  if (argc != 4)
                  {
                        printusage(argv[0]);
                  }
                  fname = argv[3];
                  break;
        case 's': command = 9;
                  printf(" - SEND PRG TO EF3 MENU\n");
                  if (argc == 4)
                  {
                        fname = argv[3];
                  }
                  else
                  {
                        fname = "ef3usb.prg";
                  }
                  break;
        default: printusage(argv[0]);
  }
  printf("\n");

  buf = (unsigned char *) malloc(0x1000000);
  filebuf = (unsigned char *) malloc(0x1000000);
  bufread = (unsigned char *) malloc(30);
  bufstart = (unsigned char *) malloc(30);

  if (fname != NULL && (command != 3 && command != 11))
  {
        if (!(fp = fopen(fname, "rb")))
        {
                fprintf(stderr, "can't open %s\n", fname);
                return 0;
        }
        read = fread (buf, 1, 0x1000000, fp);
        fclose(fp);
  }

  if (command == 7)
  {
        // COPY FILES FROM C64
        startcommand(0x07);

        printf("- Waiting for files from C64...\n");

        written = serial_read(bufstart,1);                         // get status

        int fnlen;
        while (bufstart[0] == 0)
        {
                for (i=0; i < 19; i++)
                {
                        c64filename[i]=0;
                }
                written = serial_read(bufstart,1);                         // get file length
                fnlen = bufstart[0];
                written = serial_read(c64filename, fnlen);           // get filename

                printf("Transfering %-17s  Bytes: ", c64filename);

                int ok = 0;
                int len=0;
                while (!ok)
                {
                        written = serial_read(buf+len,1);                 // get byte
                        len++;
                        printf("%6d%c%c%c%c%c%c",len,8,8,8,8,8,8);
                        written = serial_read(bufstart, 1);          // status
                        ok = bufstart[0];
                }
                printf("\n");

                // fix filename
                for(i=0; i < fnlen; i++)
                {
                        if (c64filename[i]>=0x20 && c64filename[i]<=0x5f)
                        {
                                bufstart[i]=c64filename[i];
                        }
                        else
                        {
                                bufstart[i]=0x5f;
                        }
                }

                bufstart[fnlen]='.';
                bufstart[fnlen+1]='P';
                bufstart[fnlen+4]=0;
                if (mode == 0)
                {
                        // PRG
                        bufstart[fnlen+2]='R';
                        bufstart[fnlen+3]='G';
                }
                else
                {
                        // P00
                        bufstart[fnlen+2]='0';
                        bufstart[fnlen+3]='0';
                }

                if (!(fp = fopen((char *)bufstart, "wb")))
                {
                        printf("Can't open %s for writing !\n", bufstart);
                }
                else
                {
                        if (mode == 1)
                        {
                                fwrite(p00start, 1 , 8, fp);
                                fwrite(c64filename, 1, 18, fp);
                        }
                        fwrite (buf, 1, len, fp);
                        fclose(fp);
                }

                written = serial_read(bufstart,1);                         // get status
        }
        printf("- End of transfer\n");
  }
  else if (command == 6)
  {
        // TURBO FORMAT DISK
        startcommand(0x06);

        bufstart[0] = 35;                   // normal mode
        if (mode40 == 1)
        {
                bufstart[0] = 40;
        }
        written = serial_write(bufstart,1);
        printf("Formating disk with %d tracks...\n", bufstart[0]);
        written = serial_read(bufstart,1);
  }
  else if (command == 2)
  {
        // WRITE IMAGE

          int format = 0;

          if (read == 174848 || read == 175531)
          {
                format = 35;
          }
          else if (read == 196608 || read == 197376)
          {
                format = 40;
          }
          else if (read == 819200 || read == 822400)
          {
                format = 80;
          }

          if (format == 40 && mode == 1)
          {
                printf("40 tracks D64 is not supported in Kernal mode!\n");
                goto exitpoint;
          }

          if (format == 0)
          {
                printf("Unsupported Image format!\n");
                goto exitpoint;
          }
          else
          {
                if (format == 35 || format == 40)
                {
                        printf (" - .D64 format %d tracks.\n\n", format);
                }
                else
                {
                        printf (" - .D81 format %d tracks.\n\n", format);
                        mode = 1;
                }
          }

        int track;
        int sector;
        int pos = 0;

        printf("Transferring image to C64. ");

        if (mode == 1)
        {
                  // KERNAL WRITE

                  startcommand(0x02);

                  bufstart[0] = 0x00;                   // kernal write
                  written = serial_write(bufstart,1);

                  if (verify)
                  {
                          bufstart[0] = 3;
                  }
                  else
                  {
                          bufstart[0] = 0;              // verify retries #
                  }
                  written = serial_write(bufstart,1);

                  for (track=1; track < format+1; track++)
                  {
                        int numsec;
                        if (format != 80)
                        {
                                numsec = sectorsPerTrack[track-1];
                        }
                        else
                        {
                                numsec = 40;
                        }

                        for (sector=0; sector < numsec; sector++)
                        {
                                printf("T:%2d S:%2d%c%c%c%c%c%c%c%c%c",track,sector,8,8,8,8,8,8,8,8,8);
                                fflush(stdout);

                                bufstart[0] = 0xff;                     // indicate that we are transferring a sector
                                written = serial_write(bufstart, 1);

                                sprintf((char *)bufstart,"%2d %2d",track,sector);
                                written = serial_write(bufstart, 5);       // send over the string containing track & sector

                                // calc checksum
                                checksum = 0;
                                for (i=0; i < 256; i++)
                                {
                                        checksum = checksum + buf[pos+i];
                                }
                                bufstart[0] = checksum;
                                written = serial_write(bufstart, 1);
                                if(written != 1) {
                                        printf("\n\n ERROR! Sent/received size mismatch! (K bufstart, %d)\n", written);
                                        goto exitpoint;
                                }

                                written = serial_write(buf+pos, 256);      // send the sector over
                                pos += 256;
                                if(written != 256) {
                                        printf("\n\n ERROR! Sent/received size mismatch! (K buf+pos, %d)\n", written);
                                        goto exitpoint;
                                }


                                sendindicator(format, track, sector);

                                // get ack
                                written = serial_read(bufread, 1);
                                if (bufread[0] != 0xff)
                                {
                                        printf("Error on the C64 side ... exiting...\n");
                                        goto exitpoint;
                                }
                        }
                  }
                  bufstart[0] = 0;        // end of transfer
                  written = serial_write(bufstart, 1);
                  printf("\nDone\n");

        }
        else
        {
                // TURBO WRITE

                  startcommand(0x02);

                  bufstart[0] = 0xff;                   // turbo write
                  written = serial_write(bufstart,1);

                  if (verify)
                  {
                          bufstart[0] = 3;
                  }
                  else
                  {
                          bufstart[0] = 0;              // verify retries #
                  }
                  written = serial_write(bufstart,1);

                  for (track=1; track < format+1; track++)
                  {
                        int numsec;
                        if (format != 80)
                        {
                                numsec = sectorsPerTrack[track-1];
                        }
                        else
                        {
                                numsec = 40;
                        }

                        for(int il = 0; il < interleave; il++) {
                                for(sector = numsec -1 - il; sector>=0; sector-=interleave) {

                                        printf("T:%2d S:%2d%c%c%c%c%c%c%c%c%c",track,sector,8,8,8,8,8,8,8,8,8);
                                        fflush(stdout);

                                        bufstart[0] = 0xff;                     // indicate that we are transferring a sector
                                        written = serial_write(bufstart, 1);
                                        if(written != 1) {
                                                printf("\n\n ERROR! Sent/received size mismatch! (T bufstart, %d)\n", written);
                                                goto exitpoint;
                                        }

                                        written = serial_write(buf + off(track,sector), 256);      // send the sector over
                                        if(written != 256) {
                                                printf("\n\n ERROR! Sent/received size mismatch! (T buf+off, %d)\n", written);
                                                goto exitpoint;
                                        }


                                        bufstart[0] = (unsigned char) track;
                                        bufstart[1] = (unsigned char) sector;
                                        written = serial_write(bufstart, 2);       // send over the string containing track & sector
                                        if(written != 2) {
                                                printf("\n\n ERROR! Sent/received size mismatch! (T track/sector, %d)\n", written);
                                                goto exitpoint;
                                        }

                                        sendindicator(format, track, sector);

                                        // get ack
                                        written = serial_read(bufread, 1);
                                        if (bufread[0] != 0xff)
                                        {
                                                printf("Error on the C64 side ... exiting...\n");
                                                goto exitpoint;
                                        }
                                }
                        }
                  }
                  bufstart[0] = 0;        // end of transfer
                  written = serial_write(bufstart, 1);
                  printf("\nDone\n");

        }
  }
  else if (command == 3)
  {
        // READ IMAGE

        int fnamelen = strlen(fname);
        int format = 0;
        if (fnamelen < 4 || fname[fnamelen-4]!='.')
        {
              format = 0;
        }
        else if (fname[fnamelen-1]=='1' && fname[fnamelen-2]=='8')
        {
                mode =1;
                format = 80;
        }
        else if (fname[fnamelen-1]=='4' && fname[fnamelen-2]=='6')
        {
                if (mode40 == 1)
                {
                        format = 40;
                }
                else
                {
                        format = 35;
                }
        }
        if (format == 0 || (format == 80 && mode == 0))
        {
                printf("%d Unsupported format or mode!\n", format);
                goto exitpoint;
        }

        if (mode == 1 && format == 40)
        {
                printf("40 tracks D64 is not supported in Kernal mode!\n");
                goto exitpoint;
        }

        if (format == 35 || format == 40)
        {
                printf (" - .D64 format %d tracks.\n\n", format);
        }
        else
        {
                printf (" - .D81 format %d tracks.\n\n", format);
        }

        int track;
        int sector;
        int pos = 0;

        printf("Transferring image from C64. ");

        if (mode == 1)
        {
                  // KERNAL READ

                  startcommand(0x03);

                  bufstart[0] = 0x00;                   // kernal read
                  written = serial_write(bufstart,1);

                  for (track=1; track < format+1; track++)
                  {
                        int numsec;
                        if (format != 80)
                        {
                                numsec = sectorsPerTrack[track-1];
                        }
                        else
                        {
                                numsec = 40;
                        }
                        for (sector=0; sector < numsec; sector++)
                        {
                                printf("T:%2d S:%2d%c%c%c%c%c%c%c%c%c",track,sector,8,8,8,8,8,8,8,8,8);
                                fflush(stdout);

                                bufstart[0] = 0xff;                     // indicate that we are transferring a sector
                                written = serial_write(bufstart, 1);

                                sprintf((char *)bufstart,"%2d %2d",track,sector);
                                written = serial_write(bufstart, 5);       // send over the string containing track & sector

                                written = serial_read(buf+pos, 256);      // send the sector over

                                // calc checksum
                                checksum = 0;
                                for (i=0; i < 256; i++)
                                {
                                        checksum = checksum + buf[pos+i];
                                }
                                bufstart[0] = checksum;
                                written = serial_write(bufstart, 1);     // send our checksum over

                                pos += 256;

                                sendindicator(format, track, sector);

                                // get ack
                                written = serial_read(bufread, 1);
                                if (bufread[0] != 0xff)
                                {
                                        printf("Error on the C64 side ... exiting...\n");
                                        goto exitpoint;
                                }
                        }
                  }
                  bufstart[0] = 0;        // end of transfer
                  written = serial_write(bufstart, 1);
                  printf("\nDone... Writing image with %d bytes length.\n", pos);


                   if (!(fp = fopen(fname, "wb"))) {
                    fprintf(stderr, "can't open %s\n", fname);
                    return 0;
                  }

                  written = fwrite (buf, 1, pos, fp);
                  fclose(fp);

        }
        else
        {
                // TURBO READ

                  startcommand(0x03);

                  bufstart[0] = 0xff;                   // turbo read
                  written = serial_write(bufstart,1);
                  int size = 0;

                  for (track=1; track < format+1; track++)
                  {
                        int numsec;
                        if (format != 80)
                        {
                                numsec = sectorsPerTrack[track-1];
                        }
                        else
                        {
                                numsec = 40;
                        }
                        for (sector=numsec-1; sector >=0; sector--)
                        {
                                printf("T:%2d S:%2d%c%c%c%c%c%c%c%c%c",track,sector,8,8,8,8,8,8,8,8,8);
                                fflush(stdout);

                                bufstart[0] = 0xff;                     // indicate that we are transferring a sector
                                written = serial_write(bufstart, 1);

                                bufstart[0] = (unsigned char) track;
                                bufstart[1] = (unsigned char) sector;
                                written = serial_write(bufstart, 2);       // send over the string containing track & sector

                                written = serial_read(buf + off(track,sector), 256);      // send the sector over

                                size = size+256;

                                sendindicator(format, track, sector);

                                // get ack
                                written = serial_read(bufread, 1);
                                if (bufread[0] != 0xff)
                                {
                                        printf("Error on the C64 side ... exiting...\n");
                                        goto exitpoint;
                                }
                        }
                  }
                  bufstart[0] = 0;        // end of transfer
                  written = serial_write(bufstart, 1);
                  printf("\nDone... Writing image with %d bytes length.\n", size);

                   if (!(fp = fopen(fname, "wb"))) {
                    fprintf(stderr, "can't open %s\n", fname);
                    return 0;
                  }

                  written = fwrite (buf, 1, size, fp);
                  fclose(fp);

        }

  }
  else if (command == 5)
  {
        // TEST

          buf2 = (unsigned char *) malloc(0x10);
          printf("Started Testing... (make sure all 4 jumpers are in DATA position!)\n");

          startcommand(0x05);

          int j;

          written = serial_read(buf, 1);

          for (j=0; j < 64; j++)
          {
                  for (i=0; i < 256; i++)
                  {
                        buf[0] = (unsigned char) i;
                        written = serial_write(buf, 1);
                        if (written != 1)
                        {
                                printf("ERROR - could not write all test bytes to the device!\n");
                                return 1;
                        }
                        written = serial_read(buf2, 1);
                        if (written != 1)
                        {
                                printf("ERROR - could not read back all test bytes to the device!\n");
                                return 1;
                        }
                        if (buf2[0] != (unsigned char) i)
                             {
                                printf("ERROR - Read byte ($%02X) does not match written byte ($%02X) !\n", buf2[0], i);
                                return 1;
                        }
                  }
          }

          free(buf2);
          printf("Testing was Succesfull ! Restart C64...\n");
     }
  else if (command == 0)
  {
        // EXECUTE

          // P00 ?
          int fnamelen = strlen(fname);
          if ((fname[fnamelen-3]=='P' || fname[fnamelen-3]=='p') && fname[fnamelen-2]=='0')
          {
            read = read-0x1a;    // new filelength
            for (i=0; i <read; i++)      // copy file to filebuf
            {
                buf[i] = buf[0x1A + i];
            }
          }

          buf2 = (unsigned char *) malloc(((int)read)*2);

          checksum = 0;

          for (i=0; i < read; i++)
          {
                buf2[i*2] = buf[i] & 0xF2;
                buf2[i*2+1] = ((unsigned char) (buf[i] << 4)) & 0xF2;
                if (i>1)
                {
                        checksum = checksum + buf[i];
                }
          }

          startcommand(0x00);

          bufstart[0] = 0xFF;        // Check for 4 or 8 bit !
          bufstart[1] = 0x00;

          written = serial_write(bufstart, 2);

          if (written != 2)
          {
                printf("ERROR - could not initiate transfer!\n");
                return 1;
          }

          written = serial_read(bufread, 1);

          if (written != 1)
          {
                printf("ERROR - could not read back status byte!\n");
                return 1;
          }

          bufread[0] = bufread[0] & 0xF0;       // just top 4 bits

          if (bufread[0] == 0x10)
          {
                // 8 bit transfer

                printf("Starting 8-bit transfer...\n");

                bufstart[0] = checksum;                                    // checksum

                written = serial_write(bufstart, 1);

                bufstart[0] = (unsigned char) (read&0xff);                 // len low
                bufstart[1] = (unsigned char) ((read>>8)&0xff);            // len high

                written = serial_write(bufstart, 2);

                written = serial_write(buf, read);

                if (written == -1)
                {
                      printf("ERROR - Could not transfer data !\n");
                      return 1;
                }
                printf("Wrote %d bytes\n", written);
          }
          else
          {
                // 4 bit transfer

                printf("Starting 4-bit transfer...\n");

                bufstart[0] = checksum;                                    // checksum
                bufstart[1] = (unsigned char) (checksum<<4);

                written = serial_write(bufstart, 2);

                bufstart[0] = (unsigned char) (read&0xff);                 // len low
                bufstart[1] = (unsigned char) ((read&0xff)<<4);
                bufstart[2] = (unsigned char) ((read>>8)&0xff);            // len high
                bufstart[3] = (unsigned char) (((read>>8)&0xff)<<4);

                written = serial_write(bufstart, 4);

                written = serial_write(buf2, read*2);

                if (written == -1)
                {
                      printf("ERROR - Could not transfer data !\n");
                      return 1;
                }
                printf("Wrote %d half-bytes\n", written);
        }
        free(buf2);
  }
  else if (command == 8)
  {
        // TAP WRITER

          startcommand(0x08);

        size_t size;
        size_t total = 0;
        uint8_t buffer[256];

        printf(" - Sending TAP file. Bytes sent: ");


        fp = fopen(fname, "rb");

        do
        {
            size = fread(buffer, 1, sizeof(buffer), fp);
            if (size)
            {
                total += size;
                if (serial_write(buffer, size) != size)
                {
                    printf("\nERROR!\n");
                    break;
                }
                printf("%7ld%c%c%c%c%c%c%c",total,8,8,8,8,8,8,8);
            }
        }
        while (size);

        printf("\n\nDONE!\n");

        fclose(fp);
  }
  else if (command == 11)
  {
        // TAP READER

        startcommand(0x09);

        size_t total = 0;
        uint8_t       buffer[256];

        size_t bufsize = 40000000;

        sprintf((char *)buffer, "C64-TAPE-RAW%c", 0x01);

        unsigned char * buf = (unsigned char *) malloc(bufsize);

        printf(" - Press PLAY on tape to start reading!");

                int notfinished = 1;
        do
        {
            written = serial_read(buf+total, 1);

                        if (written == 1)
                        {
                                total++;
//				printf("%7ld%c%c%c%c%c%c%c",total,8,8,8,8,8,8,8);
                        }
                        if (total > 6)	// check if we pressed run/stop
                        {
                                if (buf[total-5] == 0 &&
                                    buf[total-4] == 1 &&
                                    buf[total-3] == 2 &&
                                    buf[total-2] == 3 &&
                                    buf[total-1] == 4)
                                        {
                                                notfinished = 0;
                                        }
                        }
                        if (total == 1)
                        {
                                printf("\n\n - Reading TAP file... Please STOP the tape to finish!");
                        }
        }
        while (notfinished);

        printf("\n\nDONE!\n");

        if (!(fp = fopen(fname, "wb")))
        {
                fprintf(stderr, "can't open %s\n", fname);
                return 0;
        }

        buffer[0x0d] = buffer[0x0e] = 0x00;
        buffer[0x10] = total&0xff;
        buffer[0x11] = (total>>8)&0xff;
        buffer[0x12] = (total>>16)&0xff;

        written = fwrite (buffer, 1, 0x14, fp);		// write header

        size_t i;
        for (i=0; i < total; i++)
        {
                unsigned char b = buf[i];
                if (b != 0)
                {
                        float tmp = ((float) b) * 1.35;
                        if (tmp > 255.0)
                        {
                                b = 0;
                        }
                        else
                        {
                                b = (unsigned char) tmp;
                        }
                        // Handle $00 pause here !
                        buf[i] = b;
                }
        }

        i = 0;
        int numzero = 0;
        int start = 0;
        int num = 0;
        int totalsize = 0;
        while (i < total)
        {
                if (buf[i] != 0)
                {
                        i++;
                        num++;
                }
                else
                {
                        written = fwrite (buf + start, 1, num, fp);
                        totalsize += num;
                        numzero = 0;
                        while (i < total && buf[i] == 0)
                        {
                                i++;
                                numzero++;
                        }
                        start = i;
                        num = 0;
                        numzero = numzero * 2900;	// actual cycles
                        if (numzero > 0xffffff)
                        {
                                numzero = 0xffffff;
                        }


                        buffer[0x00] = 0x00;
                        buffer[0x01] = numzero&0xff;
                        buffer[0x02] = (numzero>>8)&0xff;
                        buffer[0x03] = (numzero>>16)&0xff;
                        written = fwrite (buffer, 1, 4, fp);		// write pause
                        totalsize += 4;
                }
        }
        if (num > 0)		// finish it off
        {
                written = fwrite (buf + start, 1, num, fp);
                totalsize += num;
        }

        fseek(fp, 0x10, SEEK_SET);

        buffer[0x00] = totalsize&0xff;
        buffer[0x01] = (totalsize>>8)&0xff;
        buffer[0x02] = (totalsize>>16)&0xff;
        buffer[0x03] = (totalsize>>24)&0xff;

        written = fwrite (buffer, 1, 4, fp);		// write length

//		written = fwrite (buf, 1, total, fp);

        fclose(fp);

        free(buf);

  }
  else if (command == 9)
  {
        // SEND PRG TO EF3 MENU

        size_t size;
        size_t total = 0;
        uint8_t buffer[65536];

        int waiting;

        do
        {
                waiting = 0;
                sprintf((char *)bufstart,"EFSTART:PRG%c",0);

                printf("Handshake: EFSTART:PRG\n");
                written = serial_write(bufstart, 12);

                written = serial_read(bufread, 5);

                if (written != 5)
                {
                        printf("Error 3 on the C64 side ... exiting...\n");
                        goto exitpoint;
                }

                printf("Response: [%c%c%c%c]\n",bufread[0],bufread[1],bufread[2],bufread[3]);

                if (bufread[0] == 'W')
                {
                        waiting = 1;
                        printf("Waiting...\n");
                }
                else if (bufread[0] != 'L')
                {
                        printf("Error on the C64 side... exiting...\n");
                        goto exitpoint;
                }
        }
        while (waiting);

        printf("\n - Sending PRG file. Bytes sent: ");

        fp = fopen(fname, "rb");

        serial_read(bufread, 2);		// get how many bytes to send

        written = bufread[0] + bufread[1]*256;

        do
        {
            size = fread(buffer, 1, written, fp);

            total += size;

            bufstart[0] = (unsigned char) (size & 0xff);
            bufstart[1] = (unsigned char) (size >> 8);

            if (serial_write(bufstart, 2) != 2)
            {
                printf("\nERROR 1!\n");
                break;
            }
            if (serial_write(buffer, size) != size)
            {
                printf("\nERROR 2!\n");
                break;
            }
            printf("%6ld%c%c%c%c%c%c",total,8,8,8,8,8,8);

        }
        while (size);

        printf("\n\nDONE!\n");

        fclose(fp);
  }
  else if (command == 10)
  {
        // SEND CRT TO EF3 MENU

        size_t  size;
        size_t total = 0;
        uint8_t       buffer[65536];

        int waiting;

        do
        {
                waiting = 0;
                sprintf((char *)bufstart,"EFSTART:CRT%c",0);

                printf("Handshake: EFSTART:CRT\n");
                written = serial_write(bufstart, 12);

                written = serial_read(bufread, 5);

                if (written != 5)
                {
                                printf("Error 3 on the C64 side ... exiting...\n");
                                goto exitpoint;
                }

                printf("Response: [%c%c%c%c]\n",bufread[0],bufread[1],bufread[2],bufread[3]);

                if (bufread[0] == 'W')
                {
                        waiting = 1;
                        printf("Waiting...\n");
                }
                else if (bufread[0] != 'L')
                {
                                printf("Error on the C64 side... exiting...\n");
                                goto exitpoint;
                }
        }
        while (waiting);

        printf("\n - Sending CRT file. Bytes sent: ");

                fp = fopen(fname, "rb");

                do
        {
                        serial_read(bufread, 2);		// get how many bytes to send

                        written = bufread[0] + bufread[1]*256;

            size = fread(buffer, 1, written, fp);

            total += size;

                        bufstart[0] = (unsigned char) (size & 0xff);
                        bufstart[1] = (unsigned char) (size >> 8);

            if (serial_write(bufstart, 2) != 2)
            {
                printf("\nERROR 1!\n");
                break;
            }
            if (serial_write(buffer, size) != size)
            {
                printf("\nERROR 2!\n");
                break;
            }
            printf("%6ld%c%c%c%c%c%c",total,8,8,8,8,8,8);

        }
        while (size);

        printf("\n\nDONE!\n");

        fclose(fp);
  }
  else if (command == 1)
  {
        // COPY

          unsigned char nexttr = 18;
          unsigned char nextse = 1;

          int prgmode = 0;

          int fnamelen = strlen(fname);
          if (fnamelen < 5 || fname[fnamelen-4]!='.')
          {
                prgmode = 1;
          }
          else if (fname[fnamelen-1]=='1' && fname[fnamelen-2]=='8')
          {
                d81 = 1;
                nexttr = 40;
                nextse = 03;
                nrTracks = 80;
          }
          else if (fname[fnamelen-1]=='1' && fname[fnamelen-2]=='7')
          {
                nrTracks = 70;
          }
          else if ((fname[fnamelen-3]=='P' || fname[fnamelen-3]=='p') &&
                   (fname[fnamelen-2]=='R' || fname[fnamelen-2]=='r') &&
                   (fname[fnamelen-1]=='G' || fname[fnamelen-1]=='g'))
          {
                prgmode = 1;
          }
          else if ((fname[fnamelen-3]=='P' || fname[fnamelen-3]=='p') &&
                    fname[fnamelen-2]=='0')
          {
                prgmode = 2;
          }

          if (mode == 0)
          {
                  startcommand(0x01);
          }

          if (prgmode != 0)
          {
                if (mode != 0)
                {
                        printf("DIR only supported on disk images!\n");
                        goto exitpoint;
                }
                ft = 0x02;      // PRG filetype

                //buf+entoff+0x05 = filename

                if (prgmode == 2)
                {
                        // P00
                        entoff = 0x08 - 0x05; //filename
                        for (i=0; i < 16; i++)
                        {
                                if (buf[entoff+0x05+i] == 0)
                                {
                                        buf[entoff+0x05+i] = 0xA0;      // fix filename
                                }
                        }
                        fileptr = read-0x1a;    // filelength
                        for (i=0; i <fileptr; i++)      // copy file to filebuf
                        {
                                filebuf[i] = buf[0x1A + i];
                        }
                }
                else
                {
                        // PRG
                        fileptr = read;
                        entoff = fileptr;
                        int stop = 0;
                        // check filename start
                        int fnamelen = strlen(fname);
                        int start = fnamelen-1;
                        while (start > 0)
                        {
                                if (fname[start] == '\\' || fname[start] == '/')
                                {
                                        start = start + 1;
                                        break;
                                }
                                start = start-1;
                        }

                        for (i=start+0; i < start+16; i++)
                        {
                                if (i>=strlen(fname) || stop)
                                {
                                        buf[entoff+0x05+(i-start)]=0xA0;            // pad
                                }
                                else
                                {
                                        if (fname[i] == '.' && i==strlen(fname)-4)
                                        {
                                                stop = 1;
                                                buf[entoff+0x05+(i-start)]=0xA0;            // pad
                                        }
                                        else if (fname[i] < 0x60)
                                        {
                                                buf[entoff+0x05+(i-start)] = fname[i];
                                        }
                                        else
                                        {
                                                buf[entoff+0x05+(i-start)] = fname[i]-0x20;
                                        }
                                }
                        }
                        for (i=0; i <fileptr; i++)      // copy file to filebuf
                        {
                                filebuf[i] = buf[i];
                        }
                }
                for (i=0; i < 16; i++)
                {
                        c64filename[i] = buf[entoff+0x05+i];
                        if (c64filename[i] == 0xA0)
                        {
                                c64filename[i] = ' ';
                        }
                }
                c64filename[i] = 0;

                printf(" PRG %s %3d", c64filename, fileptr/256);

                if (sendfile())
                {
                        goto exitpoint;
                }
          }
          else
          {
                  int tt = 0x90;
                  if (d81 == 1)
                  {
                        tt = 0x04;
                  }
                  for (i=0; i < 23; i++)
                  {
                          c64filename[i] = buf[off(nexttr,0)+tt+i];
                          if (c64filename[i] == 0xA0)
                          {
                                c64filename[i] = ' ';
                          }
                  }
                  c64filename[16] = '"';
                  c64filename[17] = ',';
                  printf("    \"%s\n",c64filename);

                  while (nexttr != 0)
                  {
                          int diroff = off(nexttr,nextse);
                          if (diroff == -1)
                          {
                                goto exitpoint;
                          }
                          nexttr = buf[diroff+0];
                          nextse = buf[diroff+1];
                //          printf("lin: $%x next tr %d se %d\n", diroff, nexttr, nextse);

                          int pos = 0;
                          while (pos < 8)
                          {
                                entoff = diroff + pos*0x20;
                                ft = buf[entoff+0x02];
                                int locked = 0;
                                int splat = 0;
                                if (ft&0x40)
                                {
                                        locked = 1;
                                }
                                if (ft&0x80)
                                {
                                        splat = 1;
                                }
                                ft = ft & 0x07;
                                unsigned char lc = ' ';
                                if (locked)
                                {
                                        lc = '>';
                                }
                                else if (splat)
                                {
                                        lc = ' ';
                                }
                                unsigned char filetr = buf[entoff+0x03];
                                unsigned char filese = buf[entoff+0x04];
                                int sizese = buf[entoff+0x1e] + buf[entoff+0x1f]*256;

                                for (i=0; i < 16; i++)
                                {
                                        c64filename[i] = buf[entoff+0x05+i];
                //                        printf("%d\n", c64filename[i]);
                                        if (c64filename[i] == 0xA0)
                                        {
                                                c64filename[i] = ' ';
                                        }
                                }
                                c64filename[i] = 0;

                                if (!(ft == 00 && !locked && !splat))
                                {
                                        printf("%c%s %s %3d", lc, filetypes[ft], c64filename, sizese);
                                        int valid = 1;
                                        if (!d81 && filetr == 18 && (filese == 0 || filese == 1))
                                        {
                                                valid = 0;
                                        }
                                        if (valid && (ft == 0x02 || ft == 0x01))  // PRG or SEQ
                                        {
                                                usednum = 0;
                                                int ok = 1;
                                                int corrupted = 0;
                                                fileptr = 0;
                                                while (ok)
                                                {
                                                        for (i=0; i < usednum; i++)
                                                        {
                                                                if (usedtr[usednum] == filetr && usedse[usednum] == filese)
                                                                {
                                                                        corrupted = 1;
                                                                        ok = 0;
                                                                        break;
                                                                }
                                                        }

                                                        if (!corrupted)
                                                        {
                                                                usedtr[usednum] = filetr;
                                                                usedse[usednum] = filese;
                                                                usednum++;

                                                                int cs = off(filetr, filese);
                                                                if (cs == -1)
                                                                {
                                                                        corrupted = 2;
                                                                        ok = 0;
                                                                }

                                                                // next file pointer
                                                                filetr = buf[cs+0x00];
                                                                filese = buf[cs+0x01];

                                                                int secsize = 254;

                                                                if (filetr == 0x00)     // last sector
                                                                {
                                                                        secsize = filese-1;
                                                                        ok = 0;         // exit
                                                                }
                                                                for (i=0; i < secsize; i++)
                                                                {
                                                                        filebuf[fileptr] = buf[cs+0x02+i];
                                                                        fileptr++;
                                                                }
                                                         }
                                                }
                                                if (corrupted)
                                                {
                                                        if (corrupted == 1)
                                                        {
                                                                printf(" - File Loop detected - corrupted file!\n");
                                                        }
                                                }
                                                else
                                                {
                                                        if (mode == 0)
                                                        {
                                                                if (sendfile())
                                                                {
                                                                        goto exitpoint;
                                                                }

                                                                //FILE * fp1 = fopen (c64filename, "wb");
                                                                //fwrite(filebuf, 1, fileptr, fp1);
                                                                //fclose(fp1);

                                                        }
                                                        else
                                                        {
                                                                printf("\n");
                                                        }
                                                }
                                        }
                                        else
                                        {
                                                if (mode != 1)
                                                {
                                                        printf(" - skipping\n");
                                                }
                                                else
                                                {
                                                        printf("\n");
                                                }
                                        }
                                }

                                pos++;
                          }

                  }
          }
          if (mode == 0)
          {
                   bufstart[0] = 0;        // end of transfer
                   written = serial_write(bufstart, 1);
          }

  // END OF COPY
  }

exitpoint:
  free(buf);
  free(filebuf);
  free(bufstart);
  free(bufread);

  close_serial();
}
