/* bcmpatch —— BCM4345C0 完整 patchram 下载 + 切 2M */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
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
static int fd;
static int setbaud(unsigned sp){
    struct t2 t; memset(&t,0,sizeof t);
    if(ioctl(fd,TCGETS2,&t)<0) return -1;
    t.c_iflag=0;t.c_oflag=0;t.c_lflag=0;
    t.c_cflag &= ~(CSIZE|CSTOPB|PARENB|PARODD);
    t.c_cflag |= (CS8|CREAD|CLOCAL|CRTSCTS);
    t.c_cflag &= ~(0010017); t.c_cflag |= BOTHER;
    t.c_ispeed=sp;t.c_ospeed=sp;t.c_cc[6]=1;t.c_cc[5]=0;
    return ioctl(fd,TCSETS2,&t);
}
static int rdto(unsigned char*b,int max,int ms){
    int got=0;
    for(int i=0;i<ms/10+1 && got<max;i++){
        int n=read(fd,b+got,max-got);
        if(n>0){got+=n; if(got>=2){int need=b[1]+2; if(got>=need)break;}}
        usleep(10000);
    }
    return got;
}
/* 发一条 HCI 命令，等 Command Complete（opcode 匹配） */
static int cmd(uint16_t op,const unsigned char*p,int len,int ms){
    unsigned char b[300]; int k=0;
    b[k++]=0x01; b[k++]=op&0xff; b[k++]=(op>>8)&0xff; b[k++]=len&0xff;
    if(len){memcpy(b+k,p,len); k+=len;}
    if(write(fd,b,k)!=k){perror("write");return -1;}
    for(int t=0;t<ms/10+1;t++){
        int n=rdto(b,256,10);
        if(n>=7 && b[0]==0x04 && b[1]==0x0e){
            /* 04 0E len numop oplo ophi status */
            if(b[4]==(op&0xff) && b[5]==((op>>8)&0xff)){
                if(b[6]!=0) fprintf(stderr,"  op 0x%04X status=0x%02x\n",op,b[6]);
                return b[6];
            }
        }
        if(n>0 && b[0]==0x04 && b[1]==0x0f) return -2; /* Command Status */
    }
    fprintf(stderr,"  op 0x%04X timeout\n",op);
    return -1;
}
int main(int argc,char**argv){
    const char*hcd=argc>1?argv[1]:"/data/local/tmp/BCM4345C0.hcd";
    fd=open("/dev/ttyS1",O_RDWR|O_NOCTTY|O_NONBLOCK);
    if(fd<0){perror("open");return 1;}
    setbaud(115200); tcflush(fd,TCIOFLUSH); usleep(50000);

    printf("1) HCI_Reset @115200\n");
    cmd(0x0c03,NULL,0,300);

    printf("2) 0xFC2E Download_Minidriver\n");
    int r=cmd(0xfc2e,NULL,0,300); printf("   ret=%d\n",r);

    FILE*f=fopen(hcd,"rb"); if(!f){perror("hcd");return 1;}
    unsigned char buf[300]; int cnt=0,idx=0;
    printf("3) 写 RAM 记录\n");
    while(1){
        int h=fread(buf,1,3,f); if(h<3)break;
        uint16_t op=buf[0]|(buf[1]<<8); int ln=buf[2];
        if(ln>0){ if(fread(buf+3,1,ln,f)!=(size_t)ln)break; }
        int rr=cmd(op,buf+3,ln,200);
        if(rr<0){ fprintf(stderr,"   第 %d 条失败 op=0x%04X\n",idx,op); break; }
        if(++idx%50==0) printf("   ...%d 条\n",idx);
    }
    fclose(f);
    printf("   共写入 %d 条\n",idx);

    printf("4) 0xFC4E Launch_RAM\n");
    r=cmd(0xfc4e,NULL,0,300); printf("   ret=%d\n",r);

    printf("5) 0xFC18 设 2M\n");
    unsigned char vs[6]={0x00,0x00,0x80,0x84,0x1e,0x00};
    r=cmd(0xfc18,vs,6,300); printf("   ret=%d\n",r);

    setbaud(2000000); tcflush(fd,TCIOFLUSH); usleep(100000);
    printf("6) 2M 验证 Reset\n");
    unsigned char rst[4]={0x01,0x03,0x0c,0x00};
    write(fd,rst,4);
    unsigned char rb[64]; int n=rdto(rb,64,800);
    printf("   reply %d:",n); for(int i=0;i<n;i++)printf(" %02x",rb[i]); printf("\n");
    close(fd);
    return n>=7?0:9;
}
