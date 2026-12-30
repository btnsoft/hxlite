package eval.luv;

import eval.integers.Int64;
import eval.integers.UInt64;
import eval.vm.NativeThread;
import sys.thread.EventLoop;

enum abstract RunMode(Int) {
	var DEFAULT = 0;
	var ONCE = 1;
	var NOWAIT = 2;
}

private class LoopState {
	public final events:Null<EventLoop>;
	public var time:Float;
	public var stopped = false;
	public var closed = false;
	public var referenced = false;

	public function new(?events:EventLoop) {
		this.events = events;
		time = Sys.time();
	}
}

/* Reuse the VM scheduler for thread loops. Independent loops start with no handles. */
@:access(sys.thread.EventLoop)
@:access(eval.vm.NativeThread)
abstract Loop(LoopState) {
	static var shared:Loop;

	@:from static function fromHaxeEventLoop(events:EventLoop):Loop {
		if (events.handle == null) events.handle = cast new LoopState(events);
		return events.handle;
	}

	public static function defaultLoop():Loop {
		if (shared == null) shared = cast new LoopState();
		return shared;
	}

	public static function init():Result<Loop> return Ok(cast new LoopState());

	public function close():Result<Result.NoData> {
		/* The thread owns its wakeup handle for its entire lifetime. */
		if (this.events != null) return Error(UV_EBUSY);
		if (this.closed) return Error(UV_EINVAL);
		this.closed = true;
		return Ok(NoData);
	}

	public function alive():Bool {
		/* The wakeup for pending callbacks is unreferenced. */
		var e = this.events;
		return e != null && (e.repeated.length > 0 || e.closing || this.referenced);
	}

	public function run(mode:RunMode):Bool {
		var e = this.events;
		updateTime();
		while (!this.stopped && alive()) {
			e.idle();
			/* Changes to the wakeup reference take effect when its queue is consumed. */
			this.referenced = e.promised > 0;
			var wakeup = e.notified || e.closing;
			var ran = e.round(this.time) || wakeup;
			if (mode == NOWAIT || (mode == ONCE && ran) || this.stopped || !alive()) break;
			var at = e.next();
			if (at > Sys.time()) NativeThread.park(at);
			updateTime();
		}
		this.stopped = false;
		return alive();
	}

	public function stop():Void this.stopped = true;
	public function now():UInt64 return Int64.ofHxInt64(haxe.Int64.fromFloat(this.time * 1000)).toUInt64();
	public function updateTime():Void this.time = Sys.time();
}
