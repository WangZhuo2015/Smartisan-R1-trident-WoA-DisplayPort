using System;

// UcmTcpciCx build A5EE81..., VESA DP Configure VDO and TCPCI CC_STATUS.
public sealed class R1Negotiation {
    long port, lastCC, entered, requested;
    int orientation, mode, assignment;
    bool issued;
    public int Side {get{return orientation;}}
    public int Pin {get{return assignment;}}
    public long Ack {get;private set;}
    public static int Detect(int status) {
        if((status&0xe0)!=0) return 0;
        int a=status&3,b=(status>>2)&3;
        // While presenting Rd: the active CC sees Rp. While presenting Rp:
        // the active CC sees Rd (2); the other can be Ra (1) on an active cable.
        if((status&16)!=0) return a!=0 && b==0?1:b!=0 && a==0?2:0;
        return a==2 && b<=1?1:b==2 && a<=1?2:0;
    }
    public bool SamePort(LinkEvents.Item m){return port!=0 && port==m.Port;}
    public int Feed(LinkEvents.Item m) {
        if(issued || m.Port==0) return 0;
        if(m.Kind=="cc"){
            if(m.Time<lastCC)return 0;
            int side=Detect(m.Value);
            if(!SamePort(m) || side==0 || side!=orientation){
                mode=0;entered=0;requested=0;assignment=0;
            }
            orientation=side;lastCC=m.Time;port=m.Port;
            return 0;
        }
        if(!SamePort(m)||orientation==0||m.Time<lastCC||m.Time-lastCC>300000000L) return 0;
        if(m.Kind=="exit") {entered=0;requested=0;return 0;}
        if(m.Kind=="enter"){
            entered=m.Value==1 && m.Extra>0?m.Time:0;
            mode=m.Extra;requested=0;
            return 0;
        }
        if(m.Kind=="configure"){
            requested=0;
            int v=m.Value;
            if(entered==0||m.Time<entered||m.Extra!=mode||(v&0xff)!=6)return 0;
            int pin=(v>>8)&255;
            if(pin!=4 && pin!=8 && pin!=16)return 0;
            assignment=pin;requested=m.Time;
            return 0;
        }
        if(m.Kind!="reply" || requested==0 || m.Extra!=mode) return 0;
        long age=m.Time-requested;
        requested=0;
        if(m.Value!=1 || age<0 || age>20000000L) return 0;
        issued=true; Ack=m.Time;
        return (assignment==8?4:2)+orientation;
    }
}
