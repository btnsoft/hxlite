package sys.io;

/* Typed like the real one, but ISO C has no portable way to start a process with pipes. */
class Process {
	public var stdout(default, null):haxe.io.Input;
	public var stderr(default, null):haxe.io.Input;
	public var stdin(default, null):haxe.io.Output;

	public function new(cmd:String, ?args:Array<String>, ?detached:Bool):Void missing();
	public function getPid():Int return missing();
	public function exitCode(block:Bool = true):Null<Int> return missing();
	public function close():Void missing();
	public function kill():Void missing();
	private static function missing():Dynamic throw "UNSUPPORTED: sys.io.Process needs more than the standard C library";
}
