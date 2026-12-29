package haxe;

enum StackItem {
	CFunction;
	Module(m:String);
	FilePos(s:Null<StackItem>, file:String, line:Int, ?column:Int);
	Method(classname:Null<String>, method:String);
	LocalFunction(?v:Int);
}

@:allow(haxe.Exception)
@:using(haxe.CallStack)
abstract CallStack(Array<StackItem>) from Array<StackItem> {
	public var length(get, never):Int;

	inline function get_length():Int return this.length;
	public static function callStack():Array<StackItem> return NativeStackTrace.callStack();
	public static function exceptionStack(fullStack = false):Array<StackItem> {
		var all:CallStack = NativeStackTrace.exceptionStack();
		return (fullStack ? all : all.subtract(callStack())).asArray();
	}
	public static function toString(stack:CallStack):String {
		var b = new StringBuf();
		for (s in stack.asArray()) {
			b.add("\nCalled from ");
			write(b, s);
		}
		return b.toString();
	}
	/* What comes before the first run of items that is also found in the other stack. */
	public function subtract(stack:CallStack):CallStack {
		for (at in 0...this.length)
			for (from in 0...stack.length) {
				var n = 0;
				while (at + n < this.length && from + n < stack.length && Type.enumEq(this[at + n], stack[from + n])) n++;
				if (n > 0 && (at + n == this.length || from + n == stack.length)) return this.slice(0, at);
			}
		return this;
	}
	public inline function copy():CallStack return this.copy();
	@:arrayAccess public inline function get(index:Int):StackItem return this[index];
	inline function asArray():Array<StackItem> return this;

	static function write(b:StringBuf, s:Null<StackItem>):Void {
		switch s {
			case null: b.add("unknown");
			case CFunction: b.add("a C function");
			case Module(m): b.add('module $m');
			case FilePos(inner, file, line, col):
				if (inner != null) {
					write(b, inner);
					b.add(" (");
				}
				b.add('$file line $line');
				if (col != null) b.add(' column $col');
				if (inner != null) b.add(")");
			case Method(cname, meth): b.add((cname == null ? "<unknown>" : cname) + "." + meth);
			case LocalFunction(n): b.add('local function #$n');
		}
	}
}
