package eval.vm;

/* One thread. They take turns: another one runs only while this one waits in park or sleeps. */
class NativeThread {
	static var last = 0;
	static var main:NativeThread;

	public var events:Null<sys.thread.EventLoop>;

	final number:Int;
	final messages:Array<Dynamic> = [];

	public function new(?job:Void->Void) {
		number = last++;
		if (job != null) {
			self();
			start(this, job);
		}
	}
	public function id():Int return number;
	/* The interpreter of Haxe 4.3.7 reads the newest message first. */
	public function sendMessage(msg:Dynamic):Void {
		messages.unshift(msg);
		wake();
	}
	public function kill():Void throw "UNSUPPORTED: NativeThread.kill";

	public static function self():NativeThread {
		var t = running();
		if (t != null) return t;
		if (main == null) {
			main = new NativeThread();
			main.events = new sys.thread.EventLoop();
		}
		return main;
	}
	public static function readMessage(block:Bool):Dynamic {
		var box = self().messages;
		if (block) waitFor(() -> box.length > 0);
		return box.shift();
	}
	public static function yield():Void Sys.sleep(0);
	public static function delay(f:Float):Void Sys.sleep(f);

	/* Other threads run until the condition holds, at most for the given time. */
	@:allow(sys.thread) static function waitFor(ready:Void->Bool, ?timeout:Float):Bool {
		var until = timeout == null ? Math.POSITIVE_INFINITY : Sys.time() + timeout;
		while (!ready()) {
			if (Sys.time() >= until) return false;
			park(until);
		}
		return true;
	}

	static function start(t:NativeThread, job:Void->Void):Void;
	static function running():Null<NativeThread>;
	@:allow(sys.thread) static function park(until:Float):Void;
	@:allow(sys.thread) static function wake():Void;
}
