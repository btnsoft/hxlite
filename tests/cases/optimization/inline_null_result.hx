enum V { N(f:Float); S(s:String); }
class Main {
	var stack:Array<V> = [];
	function new() {}
	inline function pop():V return stack.pop();
	inline function num():Float return switch pop() { case N(x): x; case _: throw 'error'; };
	inline function add():Float return switch [pop(), pop()] { case [N(x), N(y)]: x + y; case _: throw 'error'; };
	static function main() {
		var m = new Main();
		try trace(m.num()) catch (e:haxe.Exception) trace(e.message);
		try trace(m.add()) catch (e:haxe.Exception) trace(e.message);
		try trace(switch m.stack.pop() { case N(x): x; case _: throw 'error'; }) catch (e:haxe.Exception) trace(e.message);
	}
}
