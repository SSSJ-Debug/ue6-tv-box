package com.lm.btsink;

import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Date;

/** UE6 独立入口：自持串口，跑共存版 A2dpSink（含 iPhone 推手） */
public class BtSink {

    static final String DEV = "/dev/ttyS1";
    static final String LOGF = "/data/local/tmp/btsink.log";
    static FileWriter lw;
    static final SimpleDateFormat TF = new SimpleDateFormat("HH:mm:ss.SSS");

    public static synchronized void log(String s) {
        String line = TF.format(new Date()) + " " + s;
        System.out.println(line);
        try {
            if (lw == null) lw = new FileWriter(LOGF, true);
            lw.write(line + "\n");
            lw.flush();
        } catch (Exception e) {}
    }

    public static void main(String[] a) {
        log("=== UE6 btsink start ===");
        try {
            A2dpSink sink = new A2dpSink(DEV);
            log("串口就绪 " + DEV);
            sink.startFull();
            log("已就绪：可被搜索 / 可配对 / SDP 已开");
            while (true) Thread.sleep(60000);
        } catch (Throwable t) {
            log("FATAL " + t);
            t.printStackTrace();
        }
    }
}
