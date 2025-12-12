// Console input and output.
// Input is from the keyboard or serial port.
// Output is written to the screen and serial port.

#include <stdarg.h>

#include "types.h"
#include "defs.h"
#include "param.h"
#include "traps.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "memlayout.h"
#include "mmu.h"
#include "proc.h"
#include "x86.h"
#include "defs.h"

static void consputc(int);

static int panicked = 0;

static struct {
  struct spinlock lock;
  int locking;
} cons;

static char digits[] = "0123456789abcdef";

  static void
print_x64(addr_t x)
{
  int i;
  for (i = 0; i < (sizeof(addr_t) * 2); i++, x <<= 4)
    consputc(digits[x >> (sizeof(addr_t) * 8 - 4)]);
}

  static void
print_x32(uint x)
{
  int i;
  for (i = 0; i < (sizeof(uint) * 2); i++, x <<= 4)
    consputc(digits[x >> (sizeof(uint) * 8 - 4)]);
}

  static void
print_d(int v)
{
  char buf[16];
  int64 x = v;

  if (v < 0)
    x = -x;

  int i = 0;
  do {
    buf[i++] = digits[x % 10];
    x /= 10;
  } while(x != 0);

  if (v < 0)
    buf[i++] = '-';

  while (--i >= 0)
    consputc(buf[i]);
}
//PAGEBREAK: 50

// Print to the console. only understands %d, %x, %p, %s.
  void
cprintf(char *fmt, ...)
{
  va_list ap;
  int i, c, locking;
  char *s;

  va_start(ap, fmt);

  locking = cons.locking;
  if (locking)
    acquire(&cons.lock);

  if (fmt == 0)
    panic("null fmt");

  for (i = 0; (c = fmt[i] & 0xff) != 0; i++) {
    if (c != '%') {
      consputc(c);
      continue;
    }
    c = fmt[++i] & 0xff;
    if (c == 0)
      break;
    switch(c) {
    case 'd':
      print_d(va_arg(ap, int));
      break;
    case 'x':
      print_x32(va_arg(ap, uint));
      break;
    case 'p':
      print_x64(va_arg(ap, addr_t));
      break;
    case 's':
      if ((s = va_arg(ap, char*)) == 0)
        s = "(null)";
      while (*s)
        consputc(*(s++));
      break;
    case '%':
      consputc('%');
      break;
    default:
      // Print unknown % sequence to draw attention.
      consputc('%');
      consputc(c);
      break;
    }
  }

  if (locking)
    release(&cons.lock);
}

__attribute__((noreturn))
  void
panic(char *s)
{
  int i;
  addr_t pcs[10];

  cli();
  cons.locking = 0;
  cprintf("cpu%d: panic: ", cpu->id);
  cprintf(s);
  cprintf("\n");
  getcallerpcs(&s, pcs);
  for (i=0; i<10; i++)
    cprintf(" %p\n", pcs[i]);
  panicked = 1; // freeze other CPU
  for (;;)
    hlt();
}

//PAGEBREAK: 50
#define BACKSPACE 0x100
#define CRTPORT 0x3d4
static ushort *crt = (ushort*)P2V(0xb8000);  // CGA memory

  static void
cgaputc(int c)
{
  int pos;

  // Cursor position: col + 80*row.
  outb(CRTPORT, 14);
  pos = inb(CRTPORT+1) << 8;
  outb(CRTPORT, 15);
  pos |= inb(CRTPORT+1);

  if (c == '\n')
    pos += 80 - pos%80;
  else if (c == BACKSPACE) {
    if (pos > 0) --pos;
  } else
    crt[pos++] = (c&0xff) | 0x0700;  // gray on black

  if ((pos/80) >= 24){  // Scroll up.
    memmove(crt, crt+80, sizeof(crt[0])*23*80);
    pos -= 80;
    memset(crt+pos, 0, sizeof(crt[0])*(24*80 - pos));
  }

  outb(CRTPORT, 14);
  outb(CRTPORT+1, pos>>8);
  outb(CRTPORT, 15);
  outb(CRTPORT+1, pos);
  crt[pos] = ' ' | 0x0700;
}

  void
consputc(int c)
{
  if (panicked) {
    cli();
    for(;;)
      hlt();
  }

  if (c == BACKSPACE) {
    uartputc('\b'); uartputc(' '); uartputc('\b');
  } else
    uartputc(c);
  cgaputc(c);
}

#define INPUT_BUF 128
#define MAX_COMMANDS 20
struct {
  struct spinlock lock;
  char commands[MAX_COMMANDS][INPUT_BUF];
  char buf[INPUT_BUF]; // stores current characters being typed
  uint r;  // Read index
  uint w;  // Write index
  uint e;  // Edit index
  uint curr_cmd;
} input;

#define C(x)  ((x)-'@')  // Control-x

void 
cmd_up(void)
{
	input.curr_cmd--;
		
}

  void
consoleintr(int (*getc)(void))
{
  int c;

  enum{
	  NONE,
	  SEEN,
	  BRACKET
  };
  static int state = NONE;

  acquire(&input.lock);

  while((c = getc()) >= 0){

	if (state != NONE){
		if (state == SEEN){
			if (c == '['){
				state = BRACKET;
				continue;
			}
			else{
				state = NONE;
				continue;
			}
		}
		else if (state == BRACKET){
			if (c == 'A'){
				if (input.curr_cmd > 0){
					input.curr_cmd--;
				}
				while (input.e != input.w){
					input.e--;
					consputc(BACKSPACE);
				}
				char *cmd = input.commands[input.curr_cmd];
				int len = strlen(cmd);
				for (int i = 0; i < len; i++){
					input.buf[(input.w + i) % INPUT_BUF] = cmd[i];
				}
				input.e = input.w + len;
				for (int i = 0; i < len; i++){
					consputc(input.buf[i]);
				}
			}
			else if (c == 'B'){
				if (input.curr_cmd < MAX_COMMANDS - 1){
					input.curr_cmd++;
					
					while (input.e != input.w){
						input.e--;
						consputc(BACKSPACE);
					}
					char *cmd = input.commands[input.curr_cmd];
					int len = strlen(cmd);
					
					for (int i = 0; i < len; i++){
						input.buf[(input.w + i) % INPUT_BUF] = cmd[i];
					}
					input.e = input.w + len;
					
					for (int i = 0; i < len; i++){
						consputc(cmd[i]);
					}
				}
				//state = NONE;
				//continue;
				
			}
			state = NONE;
			continue;
		}
	}

    switch(c){
	    case 27: // escape key
		    state = SEEN;
		    continue;
    case C('Z'): // reboot
      lidt(0,0);
      break;
    case C('P'):  // Process listing.
      procdump();
      break;
    case C('U'):  // Kill line.
      while(input.e != input.w &&
          input.buf[(input.e-1) % INPUT_BUF] != '\n'){
        input.e--;
        consputc(BACKSPACE);
      }
      break;
    case C('H'): case '\x7f':  // Backspace
      if (input.e != input.w) {
        input.e--;
        consputc(BACKSPACE);
      }
      break;
    default:
      //cprintf("<%d>",c);
      if (c != 0 && input.e-input.r < INPUT_BUF) { // if buffer is full, ignore character.
        c = (c == '\r') ? '\n' : c;
        input.buf[input.e++ % INPUT_BUF] = c; // character stored at current edit index.
        consputc(c); // print to console
	

        if (c == '\n') {
		int len = input.e - input.w - 1; // subtract 1 for \n
		if (len < 0){
			len = 0;
		}

		if (len >= INPUT_BUF){
			len = INPUT_BUF - 1;
		}
		for (int i = 0; i < len; i++){
			input.commands[input.curr_cmd][i] = input.buf[(input.w+i) % INPUT_BUF];
		}
		input.commands[input.curr_cmd][len] = 0; // null terminate

		
		if (input.curr_cmd < MAX_COMMANDS - 1){
			input.curr_cmd++;
		}
		cprintf("HISTORY: [%s]\n", input.commands[input.curr_cmd]);
          
	  input.w = input.e; // "clear" buffer.
          wakeup(&input.r);
        }
      }
      break;
    }
  }
  release(&input.lock);
}

  int
consoleread(struct inode *ip, uint off, char *dst, int n)
{
  uint target;
  int c;

  iunlock(ip);
  target = n;
  acquire(&input.lock);
  while(n > 0){
    while(input.r == input.w){
      if (proc->killed) {
        release(&input.lock);
        ilock(ip);
        return -1;
      }
      sleep(&input.r, &input.lock);
    }
    c = input.buf[input.r++ % INPUT_BUF];
    if (c == C('D')) {  // EOF
      if (n < target) {
        // Save ^D for next time, to make sure
        // caller gets a 0-byte result.
        input.r--;
      }
      break;
    }
    *dst++ = c;
    --n;
    if (c == '\n')
      break;
  }
  release(&input.lock);
  ilock(ip);

  return target - n;
}

  int
consolewrite(struct inode *ip, uint off, char *buf, int n)
{
  int i;

  iunlock(ip);
  acquire(&cons.lock);
  for(i = 0; i < n; i++)
    consputc(buf[i] & 0xff);
  release(&cons.lock);
  ilock(ip);

  return n;
}

  void
consoleinit(void)
{
  initlock(&cons.lock, "console");
  initlock(&input.lock, "input");

  devsw[CONSOLE].write = consolewrite;
  devsw[CONSOLE].read = consoleread;
  cons.locking = 1;
  input.curr_cmd = 0;

  ioapicenable(IRQ_KBD, 0);
}
