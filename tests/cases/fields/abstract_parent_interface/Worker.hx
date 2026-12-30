interface Task<T> {
    function label():T;
}

abstract class Base<T> implements Task<T> {
    public function show():T return label();
}

class Worker extends Base<String> {
    public function new() {}
    public function label():String return "done";
}
