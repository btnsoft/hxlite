extern class Std {
	@:deprecated('Std.is is deprecated. Use Std.isOfType instead.')
	static function is(v:Dynamic, t:Dynamic):Bool;
	static function isOfType(v:Dynamic, t:Dynamic):Bool;
	static function downcast<T:{}, S:T>(value:T, c:Class<S>):S {
		return isOfType(value, c) ? cast value : null;
	}
	@:deprecated('Std.instance() is deprecated. Use Std.downcast() instead.')
	static function instance<T:{}, S:T>(value:T, c:Class<S>):S {
		return downcast(value, c);
	}
	static function string(s:Dynamic):String;
	static function int(x:Float):Int;
	static function parseInt(x:String):Null<Int>;
	static function parseFloat(x:String):Float;
	static function random(x:Int):Int;
}
