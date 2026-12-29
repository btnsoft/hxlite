extern class Math {
	static final PI:Float = 3.141592653589793;
	static final NEGATIVE_INFINITY:Float = -1.0 / 0.0;
	static final POSITIVE_INFINITY:Float = 1.0 / 0.0;
	static final NaN:Float = Std.parseFloat("");
	static function abs(v:Float):Float;
	static function min(a:Float, b:Float):Float;
	static function max(a:Float, b:Float):Float;
	static function sin(v:Float):Float;
	static function cos(v:Float):Float;
	static function tan(v:Float):Float;
	static function asin(v:Float):Float;
	static function acos(v:Float):Float;
	static function atan(v:Float):Float;
	static function atan2(y:Float, x:Float):Float;
	static function exp(v:Float):Float;
	static function log(v:Float):Float;
	static function pow(v:Float, exp:Float):Float;
	static function sqrt(v:Float):Float;
	static function round(v:Float):Int;
	static function floor(v:Float):Int;
	static function ceil(v:Float):Int;
	static function random():Float;
	static function ffloor(v:Float):Float;
	static function fceil(v:Float):Float;
	static function fround(v:Float):Float;
	static function isFinite(f:Float):Bool;
	static function isNaN(f:Float):Bool;
}
