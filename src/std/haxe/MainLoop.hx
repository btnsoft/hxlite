package haxe;

class MainEvent {
	var f:Void->Void;
	public var nextRun(default, null):Float;
	public var priority(default, null):Int;
	public var isBlocking:Bool = true;

	@:allow(haxe.MainLoop) function new(f, p) {
		this.f = f;
		priority = p;
		nextRun = Math.NEGATIVE_INFINITY;
	}
	public function delay(t:Null<Float>) nextRun = t == null ? Math.NEGATIVE_INFINITY : Timer.stamp() + t;
	public inline function call() if (f != null) f();
	public function stop() {
		if (f == null) return;
		f = null;
		nextRun = Math.NEGATIVE_INFINITY;
		@:privateAccess MainLoop.events.remove(this);
	}
}

/* Events that keep the program alive after main has returned; the loop of the main thread runs them every round. */
@:access(haxe.MainEvent)
class MainLoop {
	static var events:Array<MainEvent> = [];

	public static var threadCount(get, never):Int;
	static function get_threadCount() return EntryPoint.threadCount;
	public static function hasEvents() return Lambda.exists(events, e -> e.isBlocking);
	public static function addThread(f:Void->Void) EntryPoint.addThread(f);
	public static function runInMainThread(f:Void->Void) EntryPoint.runInMainThread(f);
	/* The newest event runs first among those of the same priority. */
	public static function add(f:Void->Void, priority = 0):MainEvent {
		if (f == null) throw "Event function is null";
		var e = new MainEvent(f, priority), i = 0;
		while (i < events.length && events[i].priority > priority) i++;
		events.insert(i, e);
		return e;
	}
	static function nextRun():Float {
		var at = Math.POSITIVE_INFINITY;
		for (e in events) if (e.nextRun < at) at = e.nextRun;
		return at;
	}
}
