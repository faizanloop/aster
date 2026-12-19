// SPDX-License-Identifier: GPL-2.0-only
import React, {useState,useEffect} from 'react'
import {scale} from './helper'
import record from './data.json'

export default function Board(){
    const [n,update] = useState<number>(Number(scriptArgs[1]))
    const [tag,set] = useState("")
    const [ready,mark] = useState(false)
    useEffect(()=>{mark(true)}, [])
    return <main style={{gap:12}}>
        <small>{record.name}   /   {ready ? 'Online' : 'Starting'}</small>
        <h1>Points {scale(n)}</h1>
        <progress value={n} max={20} style={{borderRadius:5}}/>
        <div style={{display:'flex'}}>
            <button onClick={()=>update(x=>x+3)}>Add three</button>
            <button style={{backgroundColor:'#edf3ff',color:'#3057ad'}} onClick={()=>update(0)}>Reset</button>
        </div>
        <input value={tag} onChange={e=>set(e.target.value)} placeholder="Type a label"/>
        <h3>Label {tag}</h3>
    </main>
}
