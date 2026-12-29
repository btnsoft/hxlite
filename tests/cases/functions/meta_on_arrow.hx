class Main {
	static function main() {
		var f = @:foo x -> x + 1, g = @:a @:b (x, y) -> x * y;
		trace(f(1), g(2, 3));
		#if (undefined_flag == -1)
		trace("no");
		#elseif (haxe_ver > -1)
		trace("yes");
		#end
	}
}
