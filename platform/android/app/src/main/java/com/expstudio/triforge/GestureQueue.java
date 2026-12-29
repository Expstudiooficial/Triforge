package com.expstudio.triforge;

/** UI-thread navigation coalescer. One render may be outstanding; pending
 * input is accumulated in a bounded triple instead of posting one job per event. */
final class GestureQueue {
    static final class Job {
        final double dx,dy,wheel;final boolean finalFrame;
        Job(double dx,double dy,double wheel,boolean finalFrame){this.dx=dx;this.dy=dy;this.wheel=wheel;this.finalFrame=finalFrame;}
    }
    private boolean active,inFlight,finish;
    private double dx,dy,wheel;
    private static double bound(double value,double limit){return Math.max(-limit,Math.min(limit,value));}
    void begin(){active=true;finish=false;}
    void update(double x,double y,double z){
        if(!active||!Double.isFinite(x)||!Double.isFinite(y)||!Double.isFinite(z))return;
        dx=bound(dx+x,2000);dy=bound(dy+y,2000);wheel=bound(wheel+z,50);
    }
    void end(){if(active){active=false;finish=true;}}
    Job take(){
        if(inFlight||(!finish&&dx==0&&dy==0&&wheel==0))return null;
        Job job=new Job(dx,dy,wheel,finish);dx=dy=wheel=0;finish=false;inFlight=true;return job;
    }
    void complete(){if(!inFlight)throw new IllegalStateException("No outstanding render");inFlight=false;}
    void abandon(){active=false;finish=false;dx=dy=wheel=0;}
    boolean active(){return active;}
    boolean interacting(){return active||inFlight||finish||dx!=0||dy!=0||wheel!=0;}
}
