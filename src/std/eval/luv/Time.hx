package eval.luv;

import eval.integers.Int64;
import eval.integers.UInt64;

class Time {
	public static function getTimeOfDay():Result<{sec:Int64, usec:Int}> {
		var now = Sys.time(), seconds = Math.ffloor(now);
		return Ok({sec: Int64.ofHxInt64(haxe.Int64.fromFloat(seconds)), usec: Std.int((now - seconds) * 1e6)});
	}

	public static function hrTime():UInt64 {
		var now = Sys.time(), seconds = Math.ffloor(now);
		return Int64.ofHxInt64(haxe.Int64.fromFloat(seconds) * 1000000000 + Std.int((now - seconds) * 1e9)).toUInt64();
	}
	public static function sleep(duration:Int):Void Sys.sleep(duration / 1000);
}
