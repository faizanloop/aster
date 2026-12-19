use std::thread;
fn main(){
 let jobs:Vec<_>=(1..=5).map(|n|thread::spawn(move||n*n*n)).collect();
 let result:i32=jobs.into_iter().map(|j|j.join().unwrap()).sum();
 println!("sum {}",result);
}
