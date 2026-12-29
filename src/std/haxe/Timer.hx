package haxe;

class Timer {
	final events:sys.thread.EventLoop;
	final entry:sys.thread.EventLoop.EventHandler;

	public function new(time_ms:Int) {
		events = sys.thread.Thread.current().events;
		entry = events.repeat(() -> run(), time_ms);
	}
	public function stop() events.cancel(entry);
	public dynamic function run() {}
	public static function delay(f:Void->Void, time_ms:Int) {
		var t = new Timer(time_ms);
		t.run = () -> {
			t.stop();
			f();
		};
		return t;
	}
	public static function measure<T>(f:Void->T, ?pos:PosInfos):T {
		var t0 = stamp(), r = f();
		Log.trace((stamp() - t0) + "s", pos);
		return r;
	}
	public static inline function stamp():Float return Sys.time();
}
