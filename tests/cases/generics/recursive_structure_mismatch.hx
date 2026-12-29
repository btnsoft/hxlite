typedef Left = {id:Int, kids:Array<Left>}
typedef Right = {id:Int, kids:Array<Right>, zone:Float}

class Main {
	static function main() {
		var l:Left = {id: 1, kids: []};
		var r:Right = l;
	}
}
