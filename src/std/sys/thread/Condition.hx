package sys.thread;

import eval.vm.NativeThread;

class Condition {
	final mutex = new Mutex();
	/* one entry for each waiting thread, oldest first */
	final waiting:Array<{signalled:Bool}> = [];

	public function new():Void {}
	public function acquire():Void mutex.acquire();
	public function tryAcquire():Bool return mutex.tryAcquire();
	public function release():Void mutex.release();
	public function wait():Void {
		var me = {signalled: false};
		waiting.push(me);
		mutex.release();
		NativeThread.waitFor(() -> me.signalled);
		mutex.acquire();
	}
	public function signal():Void {
		var first = waiting.shift();
		if (first == null) return;
		first.signalled = true;
		NativeThread.wake();
	}
	public function broadcast():Void while (waiting.length > 0) signal();
}
