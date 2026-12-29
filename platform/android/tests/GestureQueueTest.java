package com.expstudio.triforge;
public class GestureQueueTest {
    private static void check(boolean yes){if(!yes)throw new AssertionError();}
    public static void main(String[] args){
        GestureQueue q=new GestureQueue();q.begin();q.update(4,5,0);
        GestureQueue.Job first=q.take();check(first!=null&&!first.finalFrame&&first.dx==4);
        for(int i=0;i<1000;i++){q.update(1,2,.1);check(q.take()==null);}
        q.end();check(q.take()==null);q.complete();
        GestureQueue.Job finalFrame=q.take();check(finalFrame!=null&&finalFrame.finalFrame&&finalFrame.dx==1000&&finalFrame.dy==2000&&finalFrame.wheel==50);
        check(q.take()==null);q.complete();check(!q.interacting());
        q.begin();q.update(2,0,0);check(q.take()!=null);q.abandon();check(q.interacting());q.complete();check(!q.interacting());
        q.begin();q.update(1,0,0);q.end();q.begin();q.update(2,0,0);
        GestureQueue.Job chained=q.take();check(chained!=null&&!chained.finalFrame&&chained.dx==3);q.complete();
        q.end();check(q.take().finalFrame);q.complete();check(!q.interacting());
        System.out.println("GestureQueue: coalesced 1000 updates with one in-flight job, final quality, cancellation and chained gestures PASS");
    }
}
