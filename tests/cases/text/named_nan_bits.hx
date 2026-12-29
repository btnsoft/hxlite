class Main {
	static function b(f:Float) {
		var y = haxe.io.Bytes.alloc(8);
		y.setDouble(0, f);
		return y.toHex();
	}
	static function main() {
		var z = 0.0, zi = 0;
		trace(b(Math.NaN), b(Math.abs(z / z)), b(Math.sqrt(-1)), b(Std.parseFloat("x")), b(5 % zi), b(Math.abs(5.5 % z)), b(Math.max(Math.NaN, 1)), b(Math.NaN + 1));
	}
}
