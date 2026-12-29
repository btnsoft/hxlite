package sys.thread;

import eval.vm.NativeThread;

abstract Thread(NativeThread) from NativeThread {
	public var events(get, never):EventLoop;

	inline function new(t:NativeThread) this = t;

	public inline function sendMessage(msg:Dynamic):Void this.sendMessage(msg);
	public static inline function current():Thread return new Thread(NativeThread.self());
	public static inline function create(job:Void->Void):Thread return new Thread(new NativeThread(job));
	public static function createWithEventLoop(job:Void->Void):Thread return create(() -> runWithEventLoop(job));

	/* A loop that is already there takes over the events of the job. */
	public static function runWithEventLoop(job:Void->Void):Void {
		var me = NativeThread.self();
		if (me.events != null) {
			job();
			return;
		}
		var loop = me.events = new EventLoop();
		try {
			job();
			loop.loop();
		} catch (e) {
			me.events = null;
			throw e;
		}
		me.events = null;
	}
	public static inline function readMessage(block:Bool):Dynamic return NativeThread.readMessage(block);
	public static inline function yield():Void NativeThread.yield();

	@:op(A == B) public inline function equals(other:Thread):Bool return this.id() == other.native().id();
	@:op(A != B) inline function differs(other:Thread):Bool return this.id() != other.native().id();
	inline function native():NativeThread return this;

	function get_events():EventLoop {
		if (this.events == null) throw new NoEventLoopException();
		return this.events;
	}
}
