package haxe.ds;

class EnumValueMap<K:EnumValue, V> extends BalancedTree<K, V> implements haxe.Constraints.IMap<K, V> {
	override function compare(a:EnumValue, b:EnumValue):Int {
		var d = Type.enumIndex(a) - Type.enumIndex(b);
		if (d != 0) return d;
		return compareArgs(Type.enumParameters(a), Type.enumParameters(b));
	}
	function compareArgs(a:Array<Dynamic>, b:Array<Dynamic>):Int {
		var d = a.length - b.length;
		if (d != 0) return d;
		for (i in 0...a.length) {
			d = compareArg(a[i], b[i]);
			if (d != 0) return d;
		}
		return 0;
	}
	function compareArg(x:Dynamic, y:Dynamic):Int {
		if (Reflect.isEnumValue(x) && Reflect.isEnumValue(y)) return compare(x, y);
		if (Std.isOfType(x, Array) && Std.isOfType(y, Array)) return compareArgs(x, y);
		return Reflect.compare(x, y);
	}
	override function copy():EnumValueMap<K, V> {
		var c = new EnumValueMap<K, V>();
		c.root = root;
		return c;
	}
}
