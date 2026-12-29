class Main {
	var haxe = false;

	static function main() {
		var trace = (v:Int) -> Sys.println("local " + v);
		trace(1);
		(trace)(2);
		var haxe = {Log:{trace:function(v:Int, i:haxe.PosInfos) Sys.println(i.methodName + " " + v)}};
		trace(3);
	}
}
