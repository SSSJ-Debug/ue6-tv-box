/* btprobe：在 2M 上发 HCI_Reset，判断芯片是否健康可用（0=OK, 1=不可用） */
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/ioctl.h>
struct t2 { uint32_t c_iflag,c_oflag,c_cflag,c_lflag; unsigned char c_line,c_cc[19]; uint32_t c_ispeed,c_ospeed; };
#ifndef TCGETS2
#define TCGETS2 _IOR('T',0x2A,struct t2)
#endif
#ifndef TCSETS2
#define TCSETS2 _IOW('T',0x2B,struct t2)
#endif
#ifndef BOTHER
#define BOTHER 0010000
#endif
#ifndef CRTSCTS
#define CRTSCTS 020000000000
#endif
int main(void){
    int fd=open("/dev/ttyS1",O_RDWR|O_NOCTTY|O_NONBLOCK);
    if(fd<0){printf("open_fail\n");return 1;}
    struct t2 t; memset(&t,0,sizeof t);
    if(ioctl(fd,TCGETS2,&t)<0){close(fd);printf("tcgets_fail\n");return 1;}
    t.c_iflag=0;t.c_oflag=0;t.c_lflag=0;
    t.c_cflag &= ~(CSIZE|CSTOPB|PARENB|PARODD);
    t.c_cflag |= (CS8|CREAD|CLOCAL|CRTSCTS);
    t.c_cflag &= ~(0010017); t.c_cflag |= BOTHER;
    t.c_ispeed=2000000;t.c_ospeed=2000000;t.c_cc[6]=1;t.c_cc[5]=0;
    ioctl(fd,TCSETS2,&t);
    tcflush(fd,TCIOFLUSH);
    unsigned char q[4]={0x01,0x03,0x0c,0x00};
    write(fd,q,4);
    unsigned char b[64]; int got=0;
    for(int i=0;i<40 && got<7;i++){ int n=read(fd,b+got,64-got); if(n>0)got+=n; usleep(10000); }
    int ok = (got>=7 && b[0]==0x04 && b[1]==0x0e && b[3]==0x01 && b[4]==0x03 && b[5]==0x0c);
    printf("%s\n", ok?"OK 2M patched":"NOT_READY");
    close(fd);
    return ok?0:1;
}
