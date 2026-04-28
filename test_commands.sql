-- Data Definition
CREATE TABLE students (id INT, name VARCHAR(50), grade INT);
DROP TABLE students;

-- Data Manipulation
INSERT INTO students VALUES (1, 'sai', 90);
INSERT INTO students VALUES (2, 'yash', 85);
INSERT INTO students VALUES (3, 'sumanth', 92);
SELECT * FROM students;
SELECT name, grade FROM students WHERE grade > 88;
SELECT * FROM students WHERE name = 'sai' AND grade >= 90;
DELETE FROM students WHERE id = 1;

-- Indexing
CREATE INDEX idx_grade ON students (grade);
CREATE INDEX idx_id ON students (id);
SELECT * FROM students WHERE grade = 90;
SELECT * FROM students WHERE grade > 88;
SELECT * FROM students WHERE id = 2;

CREATE TABLE xyz (id INT, name VARCHAR(50), grade INT);
INSERT INTO xyz VALUES (1, 'alpha', 70);
INSERT INTO xyz VALUES (2, 'beta', 80);
CREATE INDEX idx_xyz_grade ON xyz (grade);
SELECT * FROM xyz WHERE grade >= 75;