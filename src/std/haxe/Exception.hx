package haxe;

class Exception {
	public var message(get, never):String;
	public var stack(get, never):CallStack;
	public var previous(get, never):Null<Exception>;
	public var native(get, never):Any;

	@:noCompletion var __message:String;
	@:noCompletion var __previous:Null<Exception>;
	@:noCompletion var __native:Any;
	@:noCompletion var __stack:CallStack;

	static function caught(value:Any):Exception {
		if (Std.isOfType(value, Exception)) return value;
		return new ValueException(value, null, value);
	}
	static function thrown(value:Any):Any {
		if (Std.isOfType(value, Exception)) return (value : Exception).native;
		return new ValueException(value);
	}
	public function new(message:String, ?previous:Exception, ?native:Any):Void {
		__message = message;
		__previous = previous;
		__native = native == null ? (this : Dynamic) : native;
		__stack = native == null ? NativeStackTrace.callStack(this) : NativeStackTrace.exceptionStack();
	}
	function unwrap():Any return __native;
	public function toString():String return message;
	public function details():String {
		var parts = [];
		var e:Null<Exception> = this, inner:Null<Exception> = null;
		while (e != null) {
			var stack = inner == null ? e.stack : e.stack.subtract(inner.stack);
			parts.unshift("Exception: " + (previous == null ? e.toString() : e.message) + CallStack.toString(stack));
			inner = e;
			e = e.previous;
		}
		return parts.join("\n\nNext ");
	}
	function get_message():String return __message;
	function get_previous():Null<Exception> return __previous;
	function get_native():Any return __native;
	function get_stack():CallStack return __stack;
}
