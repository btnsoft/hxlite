class Main { static function log(i:Int):Void trace(i); static function main() { [1].map(function(x):Void {}); Lambda.iter([1], x -> log(x)); haxe.Timer.delay(() -> log(2), 1);
	[1, 2].map(x -> log(x)); } }
