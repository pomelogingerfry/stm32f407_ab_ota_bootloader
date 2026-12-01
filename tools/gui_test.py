import sys
from PyQt5.QtWidgets import QApplication, QMainWindow, QPushButton, QVBoxLayout, QWidget

app = QApplication(sys.argv)
win=QWidget()
win.setWindowTitle("My PyQt5 Window")
win.show()
sys.exit(app.exec_())
