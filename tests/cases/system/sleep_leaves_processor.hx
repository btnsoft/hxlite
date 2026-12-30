/* Waiting must not keep the processor busy. */
class Main {
	static function idles(wait:Void->Void):Bool {
		final wall = Sys.time(), cpu = Sys.cpuTime();
		wait();
		final waited = Sys.time() - wall, used = Sys.cpuTime() - cpu;
		return waited > 0.29 && used < waited / 2;
	}

	static function main() {
		Sys.println("sleep " + idles(() -> Sys.sleep(0.3)));
		Sys.println("lock " + idles(() -> new sys.thread.Lock().wait(0.3)));
		Sys.println("threads " + idles(() -> {
			final done = new sys.thread.Lock();
			sys.thread.Thread.create(() -> {
				Sys.sleep(0.3);
				done.release();
			});
			done.wait();
		}));
		final wall = Sys.time(), cpu = Sys.cpuTime();
		haxe.Timer.delay(() -> {
			final waited = Sys.time() - wall;
			Sys.println("timer " + (waited > 0.29 && Sys.cpuTime() - cpu < waited / 2));
		}, 300);
	}
}
