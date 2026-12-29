import sys.thread.*;
/* Every step waits for the one before, so the order does not depend on the scheduler. */
class Main {
	static function main() {
		var l = new Lock(), out = [];
		for (i in 0...3) Thread.create(() -> { for (k in 0...3) { Sys.sleep(0.002); out.push(i * 10 + k); } l.release(); });
		for (_ in 0...3) l.wait();
		out.sort(Reflect.compare);
		Sys.println(out);
		Sys.println(l.wait(0.001));
		/* waiting inside a callback */
		var d = new Deque<Int>();
		var sums = [1, 2].map(k -> { Thread.create(() -> { for (x in [5, 6].map(x -> { Sys.sleep(0.002); return x * k; })) d.add(x); }); return d.pop(true) + d.pop(true); });
		Sys.println(sums);
		/* messages both ways */
		var me = Thread.current();
		var echo = Thread.create(() -> while (true) { var m:Int = Thread.readMessage(true); if (m < 0) break; me.sendMessage(m * 2); });
		for (i in 0...3) { echo.sendMessage(i); Sys.println((Thread.readMessage(true) : Int)); }
		echo.sendMessage(-1);
		/* the newest message comes first */
		for (i in 0...3) me.sendMessage(i);
		Sys.println([for (_ in 0...3) (Thread.readMessage(true) : Int)]);
		/* owner, thread local values */
		var m = new Mutex(), t = new Tls<Int>();
		m.acquire(); m.acquire(); t.value = 1;
		Thread.create(() -> { Sys.println(m.tryAcquire() + " " + t.value); t.value = 2; l.release(); m.acquire(); Sys.println("mine"); m.release(); l.release(); });
		l.wait(); m.release(); m.release(); l.wait();
		Sys.println(t.value);
		var s = new Semaphore(1);
		Sys.println([s.tryAcquire(), s.tryAcquire(), s.tryAcquire(0.001)]);
		var p = new FixedThreadPool(2), done = new Lock();
		for (_ in 0...5) p.run(done.release);
		for (_ in 0...5) done.wait();
		p.shutdown();
		try p.run(() -> {}) catch (e:ThreadPoolException) Sys.println(e.message);
		/* loops */
		me.events.promise();
		Thread.create(() -> {
			try Thread.current().events catch (e:NoEventLoopException) Sys.println(e.message);
			var n = 0;
			Thread.runWithEventLoop(() -> { var h = null; h = Thread.current().events.repeat(() -> { Sys.println("tick " + ++n); if (n == 3) Thread.current().events.cancel(h); }, 1); });
			Sys.println("loop over");
			me.events.runPromised(() -> Sys.println("last"));
		});
	}
}
