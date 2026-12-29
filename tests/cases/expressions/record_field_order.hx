enum C { Red; Green; Blue; }
class Main {
	static function main() {
		var a = {x: 1, c: Red}, yes = true;
		trace(switch a { case {x: 7, c: Blue} if (!yes): 1; });
	}
}
