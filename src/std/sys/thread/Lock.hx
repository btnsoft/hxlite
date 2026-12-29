package sys.thread;

import eval.vm.NativeThread;

class Lock {
	var released = 0;

	public function new():Void {}
	public function wait(?timeout:Float):Bool {
		if (!NativeThread.waitFor(() -> released > 0, timeout)) return false;
		released--;
		return true;
	}
	public function release():Void {
		released++;
		NativeThread.wake();
	}
}
