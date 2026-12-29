package sys.thread;

class NoEventLoopException extends haxe.Exception {
	public function new(msg:String = "Event loop is not available. Refer to sys.thread.Thread.runWithEventLoop.", ?previous:haxe.Exception) super(msg, previous);
}
