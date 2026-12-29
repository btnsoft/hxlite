class StringBuf {
	public var length(get, never):Int;
	final b:Dynamic;

	public function new() b = create();
	function get_length():Int return size(b);
	public function add<T>(x:T):Void append(b, Std.string(x));
	public function addChar(c:Int):Void appendChar(b, c);
	public function addSub(s:String, pos:Int, ?len:Int):Void {
		if (s == null) throw "Null Access";
		if (len == null) append(b, s.substr(pos));
		else if (len > 0) append(b, s.substr(pos, len));
	}
	public function toString():String return contents(b);

	extern static function create():Dynamic;
	extern static function size(b:Dynamic):Int;
	extern static function append(b:Dynamic, s:String):Void;
	extern static function appendChar(b:Dynamic, c:Int):Void;
	extern static function contents(b:Dynamic):String;
}
