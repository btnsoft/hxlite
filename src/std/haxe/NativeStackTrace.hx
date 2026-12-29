package haxe;

import haxe.CallStack.StackItem;

/* Turns the frames kept by the machine into stack items. */
@:noCompletion class NativeStackTrace {
	/* class, method, local function number, file, line, column for every frame; innermost first */
	static function frames(thrown:Bool, skip:Dynamic):Array<Dynamic>;

	static public function saveStack(exception:Any):Void {}
	static public function callStack(?skip:Dynamic):Array<StackItem> return items(frames(false, skip));
	static public function exceptionStack():Array<StackItem> {
		var r = items(frames(true, null));
		r.reverse();
		return r;
	}
	static public function toHaxe(s:Array<StackItem>, skip:Int = 0):Array<StackItem> return skip > 0 ? s.slice(skip) : s;

	static function items(f:Array<Dynamic>):Array<StackItem> {
		var r = [], i = 0;
		while (i < f.length) {
			var place = f[i + 2] > 0 ? LocalFunction(f[i + 2]) : Method(f[i], f[i + 1]);
			r.push(FilePos(place, f[i + 3], f[i + 4], f[i + 5]));
			i += 6;
		}
		return r;
	}
}
