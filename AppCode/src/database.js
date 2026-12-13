import { initializeApp } from "@firebase/app";
import { getDatabase } from "@firebase/database";

import { getAuth } from "@firebase/auth";

const firebaseConfig = {
  apiKey: "AIzaSyByS6w7S7xJol6hBMkEH6QK0DNHsa6c5CU",
  authDomain: "myosa-3.firebaseapp.com",
  databaseURL: "https://myosa-3-default-rtdb.firebaseio.com/",
  projectId: "myosa-3",
  storageBucket: "myosa-3.firebasestorage.app",
  messagingSenderId: "663467455606",
  appId: "1:663467455606:web:92de401cd3e832310d1b57",
};

const app = initializeApp(firebaseConfig);
export const auth = getAuth(app);
export const database = getDatabase(app);
export const sessionIndex =
  firebaseConfig.databaseURL + "DataCollection.json?shallow=true";
