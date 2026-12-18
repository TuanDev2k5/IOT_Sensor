package vn.iot26.indoor;

import org.junit.Test;
import static org.junit.Assert.*;

/** Radio replays and timing/loss regressions, not physical positioning accuracy tests. */
public class PositionStabilityTest {
    @Test public void rangesAndNearestFollowMap() {
        FingerprintEngine.Snapshot s=new FingerprintEngine.Snapshot();
        assertEquals(-1,s.nearest());
        s.available=true;s.x=.5;s.y=.25;
        assertEquals(0,s.nearest());assertEquals(Math.hypot(.5,.25),s.range(0),1e-8);
        s.y=.75;assertEquals(2,s.nearest());
        s.x=2.5;assertEquals(1,s.nearest());
        assertEquals(Math.sqrt(10),FingerprintEngine.separation(1,2),1e-8);
    }
    @Test public void sparseFreshAdvertisingSurvivesButOfflineBoardExpires() {
        FingerprintEngine e=new FingerprintEngine();
        for(int t=1000;t<=7000;t+=3000)
            for(int id=1;id<=3;id++) e.add(MobileContractTest.frame(id,100,0,1),-60,t);
        FingerprintEngine.Snapshot s=e.snapshot(7100);
        assertTrue(s.available);assertEquals(10000,s.windowMs);
        assertFalse(e.current(12001).available);
        samples(e,PHOTO_B,13000);assertTrue(e.snapshot(13000).available);
    }
    @Test public void oneBadWindowDoesNotTeleportAcrossDesk() {
        FingerprintEngine e=new FingerprintEngine();samples(e,reference(0),1000);
        FingerprintEngine.Snapshot first=e.snapshot(1000);
        samples(e,reference(3),6000);
        FingerprintEngine.Snapshot spike=e.snapshot(6000);
        assertTrue(Math.hypot(spike.x-first.x,spike.y-first.y)<=.081);
    }
    @Test public void roomGeometryAndJson() throws Exception {
        double[] p=FingerprintEngine.locateRoom(new Double[]{Math.sqrt(10),Math.sqrt(18),Math.sqrt(2)});
        assertEquals(1,p[0],.01);assertEquals(3,p[1],.01);
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-63.},1000);
        FingerprintEngine.Snapshot s=e.snapshot(1000);
        assertEquals(2,s.nearest());assertTrue(s.y>2);
        assertEquals("room_4x4_v1",MobileEvent.create(s,"test","r1",1000).getJSONObject("frame").getString("model_id"));
    }
    private static final Double[] PHOTO_A={-59.,-64.,-66.};
    private static final Double[] PHOTO_B={-56.,-63.,-63.};
    private static void samples(FingerprintEngine e,Double[] rssi,long end) {
        for (int id=1;id<=3;id++) for (int j=2;j>=0;j--)
            e.add(MobileContractTest.frame(id,id==3?2400:100,0,1),rssi[id-1].intValue(),end-j);
    }
    private static Double[] reference(int index) {
        double[] r=FingerprintEngine.REFERENCES[index];return new Double[]{r[2],r[3],r[4]};
    }
    private static double separation(double[] a,double[] b) { return Math.hypot(a[0]-b[0],a[1]-b[1]); }
    @Test public void reportedStationaryRadioVectorsNoLongerCauseSixtySixCentimetreJump() {
        double[] a=FingerprintEngine.locate(PHOTO_A),b=FingerprintEngine.locate(PHOTO_B);
        assertTrue("The two reported radio vectors should differ by less than 20 cm",separation(a,b)<.20);
    }
    @Test public void smallNoiseNearAReferenceDoesNotPullPositionTowardsRoomCentre() {
        for (int i=0;i<4;i++) for (int j=0;j<3;j++) for (int sign:new int[]{-1,1}) {
            Double[] radio=reference(i);radio[j]+=sign;
            double[] p=FingerprintEngine.locate(radio),ref=FingerprintEngine.REFERENCES[i];
            assertTrue("A 1 dB perturbation near a measured point should stay local",Math.hypot(p[0]-ref[0],p[1]-ref[1])<.03);
        }
    }
    @Test public void crossingThirdAndFourthNeighbourBoundaryIsContinuous() {
        double[] before=FingerprintEngine.locate(PHOTO_A);
        for (int i=1;i<=100;i++) {
            Double[] radio=new Double[3];
            for (int j=0;j<3;j++) radio[j]=PHOTO_A[j]+i/100.0*(PHOTO_B[j]-PHOTO_A[j]);
            double[] next=FingerprintEngine.locate(radio);
            assertTrue("An adjacent 0.01 step must not switch the point by decimetres",separation(before,next)<.003);
            before=next;
        }
    }
    @Test public void updatesOnlyOncePerFiveSecondsDespiteRepeatedUiAndUploadReads() {
        FingerprintEngine e=new FingerprintEngine();samples(e,PHOTO_A,1000);
        FingerprintEngine.Snapshot first=e.snapshot(1000);
        samples(e,PHOTO_B,5999);
        assertEquals(first.x,e.snapshot(5999).x,0);
        double[] raw=FingerprintEngine.locate(PHOTO_B);
        FingerprintEngine.Snapshot next=e.snapshot(6000);
        // Cửa sổ sạch (IQR=0 -> conf=1) dùng alpha 0.35.
        assertEquals(first.x+.35*(raw[0]-first.x),next.x,1e-12);
        assertEquals(first.y+.35*(raw[1]-first.y),next.y,1e-12);
        for (int i=0;i<20;i++) assertEquals(next.x,e.snapshot(6000).x,0);
        assertEquals(next.x,e.snapshot(6001).x,0);
        assertTrue(Math.hypot(next.x-first.x,next.y-first.y)<.07);
    }
    @Test public void uiPollingFrequencyDoesNotMultiplyFilterStrength() {
        FingerprintEngine often=new FingerprintEngine(),rarely=new FingerprintEngine();
        samples(often,PHOTO_A,1000);samples(rarely,PHOTO_A,1000);
        often.snapshot(1000);rarely.snapshot(1000);
        for (long now=1100;now<=6000;now+=100) {
            samples(often,PHOTO_B,now);samples(rarely,PHOTO_B,now);
            often.snapshot(now);
        }
        assertEquals(rarely.snapshot(6000).x,often.snapshot(6000).x,1e-12);
        assertEquals(rarely.snapshot(6000).y,often.snapshot(6000).y,1e-12);
    }
    @Test public void uiReadsCannotAdvancePositionAheadOfTheFiveSecondUploadTick() {
        FingerprintEngine e=new FingerprintEngine();samples(e,PHOTO_A,1000);
        assertFalse(e.current(1000).available);
        FingerprintEngine.Snapshot first=e.snapshot(5000);
        assertTrue(first.available);assertEquals(first.x,e.current(5000).x,0);
        samples(e,PHOTO_B,5999); // continuous radio, no five-second outage
        samples(e,PHOTO_B,9999);
        assertEquals("A UI read cannot advance the due filter step",first.x,e.current(10000).x,0);
        FingerprintEngine.Snapshot upload=e.snapshot(10000);
        assertEquals(upload.x,e.current(10000).x,0);assertNotEquals(first.x,upload.x,0);
        assertFalse(e.current(16000).available);
    }
    @Test public void missingKitHidesPositionAndReacquisitionDoesNotReuseOldFilter() {
        FingerprintEngine e=new FingerprintEngine();samples(e,reference(0),1000);
        assertTrue(e.snapshot(1000).available);
        for (int id=1;id<=2;id++) for (int j=0;j<3;j++)
            e.add(MobileContractTest.frame(id,100,0,1),-60,7000+j);
        assertFalse("Smoothing cannot keep a missing kit alive",e.snapshot(7002).available);
        samples(e,reference(3),7100);
        FingerprintEngine.Snapshot fresh=e.snapshot(7100);
        double[] raw=FingerprintEngine.locate(fresh.rssi);
        assertTrue(fresh.available);assertEquals(raw[0],fresh.x,1e-12);assertEquals(raw[1],fresh.y,1e-12);
    }
    @Test public void resetAndLongUnobservedGapStartFromFreshEstimate() {
        FingerprintEngine e=new FingerprintEngine();samples(e,reference(0),1000);e.snapshot(1000);
        e.reset();samples(e,reference(3),2000);
        assertEquals(2.5,e.snapshot(2000).x,1e-12);
        samples(e,reference(0),20000);
        assertEquals(.5,e.snapshot(20000).x,1e-12);
    }
    @Test public void sustainedMovementConvergesWithoutFreezingOrOvershooting() {
        FingerprintEngine e=new FingerprintEngine();samples(e,reference(0),1000);e.snapshot(1000);
        double previousError=Double.POSITIVE_INFINITY;
        for (int i=1;i<=10;i++) {
            long now=1000+i*5000L;samples(e,reference(3),now);
            FingerprintEngine.Snapshot s=e.snapshot(now);
            double error=Math.hypot(2.5-s.x,.75-s.y);
            assertTrue(s.available);assertTrue(error<previousError);
            assertTrue(s.x>=.5 && s.x<=2.5 && s.y>=.25 && s.y<=.75);
            previousError=error;
        }
        assertTrue("A sustained move must eventually reach the destination",previousError<.07);
    }
    @Test public void isolatedRssiOutlierCannotDisplaceMedianPosition() {
        FingerprintEngine e=new FingerprintEngine();samples(e,PHOTO_A,1000);
        double x=e.snapshot(1000).x;
        e.add(MobileContractTest.frame(1,100,0,1),-100,1001);
        FingerprintEngine.Snapshot s=e.snapshot(1001);
        assertEquals(-59,s.rssi[0],0);assertEquals(x,s.x,0);
    }
    @Test public void interBoardBaselinesAreComputedFromActiveMap() {
        double[] desk=FingerprintEngine.baselines(false);
        assertEquals(3,desk[0],1e-9);assertEquals(1,desk[1],1e-9);assertEquals(Math.sqrt(10),desk[2],1e-9);
        double[] room=FingerprintEngine.baselines(true);
        assertEquals(4,room[0],1e-9);assertEquals(4,room[1],1e-9);assertEquals(Math.sqrt(32),room[2],1e-9);
    }
    @Test public void trilaterationRecoversExactPointFromConsistentDistances() {
        double d=Math.hypot(1.5,.5);
        double[] p=FingerprintEngine.locateByDistances(new Double[]{d,d,d},false);
        assertEquals(1.5,p[0],1e-9);assertEquals(.5,p[1],1e-9);
        double[] pr=FingerprintEngine.locateByDistances(new Double[]{Math.sqrt(10),Math.sqrt(18),Math.sqrt(2)},true);
        assertEquals(1,pr[0],1e-6);assertEquals(3,pr[1],1e-6);
    }
    @Test public void roomTrilaterationIsContinuousUnderSmallRssiNoise() {
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-63.},1000);
        FingerprintEngine.Snapshot first=e.snapshot(1000);
        samples(e,new Double[]{-71.,-76.,-64.},6000);
        FingerprintEngine.Snapshot next=e.snapshot(6000);
        assertTrue("±1 dB quanh một điểm cố định không được làm chấm nhảy xa",
            Math.hypot(next.x-first.x,next.y-first.y)<.35);
    }
    @Test public void inconsistentRoomDistancesDoNotTeleport() {
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-63.},1000);
        FingerprintEngine.Snapshot s0=e.snapshot(1000);
        samples(e,new Double[]{-59.,-59.,-59.},2000);
        samples(e,new Double[]{-59.,-59.,-59.},3500);
        samples(e,new Double[]{-59.,-59.,-59.},5000);
        samples(e,new Double[]{-59.,-59.,-59.},6001);
        FingerprintEngine.Snapshot s1=e.snapshot(6001);
        assertTrue(s1.available);
        assertEquals("Ba khoảng cách 1 m không thể khớp phòng 4 m: giữ nguyên vị trí",s0.x,s1.x,0);
        assertEquals(s0.y,s1.y,0);
    }
    @Test public void measuredDistancesFallbackNearestWhenPositionMissing() {
        FingerprintEngine.Snapshot s=new FingerprintEngine.Snapshot();
        s.available=false;
        s.distance[0]=3.0;s.distance[1]=1.0;s.distance[2]=2.0;
        assertEquals(1,s.nearestByDistance());
        assertEquals(-1,s.nearest());
    }
    @Test public void noisyRssiWindowMovesLessThanCleanWindow() {
        // Cùng một cặp median RSSI (PHOTO_A -> PHOTO_B) nhưng cửa sổ kit 1 trải rộng:
        // median giống nhau, IQR lớn -> confidence thấp -> bước dịch nhỏ hơn hẳn.
        FingerprintEngine clean=new FingerprintEngine();
        samples(clean,PHOTO_A,1000);
        FingerprintEngine.Snapshot c0=clean.snapshot(1000);
        samples(clean,PHOTO_B,6000);
        double cleanStep=Math.hypot(clean.snapshot(6000).x-c0.x,clean.snapshot(6000).y-c0.y);

        FingerprintEngine noisy=new FingerprintEngine();
        samples(noisy,PHOTO_A,1000);
        FingerprintEngine.Snapshot n0=noisy.snapshot(1000);
        int[] wide={-90,-88,-80,-72,-56,-56,-40,-32,-30,-28};
        for (int j=0;j<wide.length;j++) noisy.add(MobileContractTest.frame(1,100,0,1),wide[j],5992+j);
        for (int id=2;id<=3;id++) for (int j=0;j<3;j++)
            noisy.add(MobileContractTest.frame(id,100,0,1),(int)PHOTO_B[id-1],5999+j);
        FingerprintEngine.Snapshot n1=noisy.snapshot(6001);
        double noisyStep=Math.hypot(n1.x-n0.x,n1.y-n0.y);
        assertTrue("Cửa sổ nhiễu phải dịch ít hơn hẳn cửa sổ sạch (clean="+cleanStep+", noisy="+noisyStep+")",
            noisyStep<cleanStep*0.5);
    }
    @Test public void farRssiDistanceIsCappedToMapScale() {
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-90.},1000);
        FingerprintEngine.Snapshot s=e.snapshot(1000);
        assertEquals("Khoảng cách RSSI xa phải bị chặn ở 1.25×đường chéo bản đồ",
            1.25*Math.sqrt(32),s.distance[2],1e-9);
    }
    private static void noisySamples(FingerprintEngine e,Double[] medians,long end) {
        for (int id=1;id<=3;id++) {
            int m=medians[id-1].intValue();
            int[] vals={m-30,m-30,m-1,m+1,m+30,m+30};
            for (int j=0;j<vals.length;j++) e.add(MobileContractTest.frame(id,100,0,1),vals[j],end-5+j);
        }
    }
    @Test public void noisySameDirectionDriftIsNeverBoosted() {
        // Tái hiện drift thật P1/P4: raw liên tiếp trôi CÙNG HƯỚNG nhưng cửa sổ
        // trải rộng (IQR lớn, conf<=0.5) -> không được boost, mỗi bước <= 8 cm.
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-63.},1000);
        FingerprintEngine.Snapshot prev=e.snapshot(1000);
        Double[][] wins={{-74.,-75.,-63.},{-76.,-75.,-63.},{-78.,-75.,-63.}};
        for (int k=0;k<wins.length;k++) {
            long end=6000+k*5000L;
            noisySamples(e,wins[k],end);
            FingerprintEngine.Snapshot s=e.snapshot(end+1);
            double step=Math.hypot(s.x-prev.x,s.y-prev.y);
            assertTrue("Drift cùng chiều trong cửa sổ ồn không được boost (step="+step+", k="+k+")",step<=.081);
            prev=s;
        }
    }
    @Test public void cleanSameDirectionMovementIsBoostedAfterTwoSteps() {
        FingerprintEngine e=new FingerprintEngine();e.configure(true,new double[]{-59,-59,-59});
        samples(e,new Double[]{-72.,-75.,-63.},1000);
        FingerprintEngine.Snapshot prev=e.snapshot(1000);
        Double[][] wins={{-74.,-75.,-63.},{-76.,-75.,-63.},{-78.,-75.,-63.}};
        double last=0;
        for (int k=0;k<wins.length;k++) {
            long end=6000+k*5000L;
            samples(e,wins[k],end);
            FingerprintEngine.Snapshot s=e.snapshot(end+1);
            last=Math.hypot(s.x-prev.x,s.y-prev.y);
            if (k<2) assertTrue("Bước đầu vẫn bị chặn <=8 cm (step="+last+", k="+k+")",last<=.081);
            prev=s;
        }
        assertTrue("Cửa sổ sạch cùng hướng >=2 bước phải được boost (step="+last+")",last>.5);
    }
}
