package sys.io;

/* Open files by number; 0, 1 and 2 are the standard streams of the process. What follows rename is in os.c. */
@:noCompletion class OpenFiles {
	public static function open(path:String, mode:String):Int;
	public static function close(f:Int):Void;
	public static function write(f:Int, b:haxe.io.RawBytes, pos:Int, len:Int):Void;
	public static function flush(f:Int):Void;
	public static function getc(f:Int):Int;
	public static function read(f:Int, b:haxe.io.RawBytes, pos:Int, len:Int):Int;
	public static function seek(f:Int, p:Int, from:Int):Void;
	public static function tell(f:Int):Int;
	public static function eof(f:Int):Bool;
	public static function exists(path:String):Bool;
	public static function isDirectory(path:String):Bool;
	public static function remove(path:String, directory:Bool):Void;
	public static function rename(path:String, to:String):Void;
	public static function cwd():String;
	public static function program():String;
	public static function fullPath(path:String):String;
	public static function makeDirectory(path:String):Void;
	public static function list(path:String):Array<String>;
	public static function info(path:String):Array<Dynamic>;
	public static function enter(path:String):Void;
	public static function putEnv(name:String, value:Null<String>):Void;
	public static function environment():Array<String>;
	public static function command(text:String):Int;
	public static function startProcess(cmd:String, args:Array<String>):Dynamic;
	public static function processPid(proc:Dynamic):Int;
	public static function waitProcess(proc:Dynamic):Int;
	public static function killProcess(proc:Dynamic):Void;
	public static function closeProcess(proc:Dynamic):Void;
	public static function closeProcessInput(proc:Dynamic):Void;
	public static function readProcess(proc:Dynamic, b:haxe.io.RawBytes, pos:Int, len:Int, error:Bool):Int;
	public static function writeProcess(proc:Dynamic, b:haxe.io.RawBytes, pos:Int, len:Int):Int;
	public static function key(echo:Bool):Int;
}
