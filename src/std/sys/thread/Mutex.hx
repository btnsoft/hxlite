package sys.thread;

import eval.vm.NativeThread;

/* The owner may take it again and has to release it as often. */
class Mutex {
	var owner:Null<NativeThread>;
	var times = 0;

	public function new():Void {}
	public function acquire():Void {
		var me = NativeThread.self();
		NativeThread.waitFor(() -> owner == null || owner == me);
		owner = me;
		times++;
	}
	public function tryAcquire():Bool {
		var me = NativeThread.self();
		if (owner != null && owner != me) return false;
		owner = me;
		times++;
		return true;
	}
	public function release():Void {
		if (times == 0 || --times > 0) return;
		owner = null;
		NativeThread.wake();
	}
}
