abstract A(Dynamic) from Bool to Float {}
abstract B(Dynamic) to A to Dynamic {}
class Main { static function main() { var a:{x:Null<Float>} = (null : {x:Null<B>}); trace(a); } }
